#include "sd_spi.h"

#include <stdbool.h>
#include <stddef.h>

extern bool storage_cancelled(void);

#ifdef SD_SPI_NATIVE_TEST
static void init_pins(void);
static void select_card(bool selected);
static uint8_t exchange(uint8_t tx);
static uint32_t now_us(void);
#else
#ifndef PICOVGA_PGA2350
#error "SD SPI0 pins are reserved for VGA on the Olimex board"
#endif
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "pico/time.h"

enum { PIN_RX = 32, PIN_CS_SD = 33, PIN_SCK = 34, PIN_TX = 35 };

static void init_pins(void)
{
    gpio_pull_up(PIN_CS_SD);
    gpio_init(PIN_CS_SD);
    gpio_put(PIN_CS_SD, true);
    gpio_set_dir(PIN_CS_SD, GPIO_OUT);
    spi_init(spi0, 400000); /* 8-bit, mode 0, MSB first */
    gpio_pull_up(PIN_RX);
    gpio_set_function(PIN_RX, GPIO_FUNC_SPI);
    gpio_set_function(PIN_TX, GPIO_FUNC_SPI);
    gpio_set_function(PIN_SCK, GPIO_FUNC_SPI);
    busy_wait_us_32(1000); /* supply settling, CS high */
}

static void select_card(bool selected)
{
    gpio_put(PIN_CS_SD, !selected);
}

static uint8_t exchange(uint8_t tx)
{
    /* The master clocks one fixed-length frame independent of card presence. */
    uint8_t rx;
    spi_write_read_blocking(spi0, &tx, &rx, 1);
    return rx;
}

static uint32_t now_us(void)
{
    return time_us_32();
}
#endif

enum { INIT_US = 1500000, IO_US = 750000 };
static uint32_t sectors;
static bool block_addressed;

void sd_forget(void)
{
    sectors = 0;
    block_addressed = false;
}

uint32_t sd_sector_count(void)
{
    return sectors;
}

static void release_card(void)
{
    select_card(false);
    exchange(0xff); /* clock MISO release, also separates consecutive commands */
}

static uint8_t check(uint32_t deadline)
{
    if (storage_cancelled()) return SD_ERR_CANCELLED;
    return (int32_t)(now_us() - deadline) >= 0 ? SD_ERR_TIMEOUT : SD_OK;
}

/* Poll for an exact byte (ready), or the first non-FF byte (data token). */
static uint8_t wait_byte(uint32_t deadline, bool ready, uint8_t *rx)
{
    for (;;) {
        uint8_t err = check(deadline);
        if (err) return err;
        *rx = exchange(0xff);
        if ((*rx == 0xff) == ready) return SD_OK;
    }
}

/* Leaves CS asserted on every path. Caller clocks release after any payload. */
static uint8_t command(unsigned cmd, uint32_t arg, uint32_t deadline, uint8_t *r1)
{
    select_card(true);
    uint8_t err = wait_byte(deadline, true, r1);
    if (err) return err;
    exchange((uint8_t)(0x40 | cmd));
    for (int shift = 24; shift >= 0; shift -= 8)
        exchange((uint8_t)(arg >> shift));
    exchange(cmd == 0 ? 0x95 : cmd == 8 ? 0x87 : 0xff);
    for (unsigned i = 0; i < 8; ++i) {
        *r1 = exchange(0xff);
        if (!(*r1 & 0x80)) return SD_OK;
    }
    return SD_ERR_TIMEOUT;
}

static uint8_t expect_r1(uint8_t r1, uint8_t expected)
{
    if (r1 == expected) return SD_OK;
    if (r1 & 4u) return SD_ERR_UNSUPPORTED;
    if (r1 & 0x60u) return SD_ERR_RANGE;
    return SD_ERR_PROTOCOL;
}

static uint8_t short_command(unsigned cmd, uint32_t arg, uint32_t deadline,
                             uint8_t *r1)
{
    uint8_t err = command(cmd, arg, deadline, r1);
    release_card();
    return err;
}

static uint32_t response32(void)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value = (value << 8) | exchange(0xff);
    return value;
}

static uint8_t read_block(uint8_t *out, unsigned length, uint32_t deadline)
{
    uint8_t token;
    uint8_t err = wait_byte(deadline, false, &token);
    if (err) return err;
    if (token != 0xfe) return SD_ERR_PROTOCOL;
    for (unsigned i = 0; i < length; ++i) out[i] = exchange(0xff);
    exchange(0xff);
    exchange(0xff);
    return check(deadline);
}

static uint8_t decode_csd(const uint8_t csd[16], bool hc, uint32_t *count)
{
    unsigned version = csd[0] >> 6;
    uint64_t n;
    if (version == 1 && hc) {
        uint32_t size = ((uint32_t)(csd[7] & 63) << 16) |
                        ((uint32_t)csd[8] << 8) | csd[9];
        n = ((uint64_t)size + 1) << 10;
    } else if (version == 0 && !hc) {
        unsigned len = csd[5] & 15;
        if (len < 9 || len > 11) return SD_ERR_UNSUPPORTED;
        unsigned size = ((csd[6] & 3u) << 10) | (csd[7] << 2) | (csd[8] >> 6);
        unsigned mult = ((csd[9] & 3u) << 1) | (csd[10] >> 7);
        n = (uint64_t)(size + 1) << (mult + 2 + len - 9);
        if (n > (UINT64_C(1) << 23)) return SD_ERR_UNSUPPORTED; /* byte address */
    } else {
        return SD_ERR_UNSUPPORTED;
    }
    if (n > UINT32_MAX) return SD_ERR_UNSUPPORTED;
    *count = (uint32_t)n;
    return SD_OK;
}

uint8_t sd_probe(void)
{
    sd_forget();
    if (storage_cancelled()) return SD_ERR_CANCELLED;
    init_pins();
    for (unsigned i = 0; i < 10; ++i) exchange(0xff); /* >=74 idle clocks */
    uint32_t deadline = now_us() + INIT_US;
    uint8_t r1, err;
    do {
        err = short_command(0, 0, deadline, &r1);
        if (!err) break;
        if (err != SD_ERR_TIMEOUT) return err;
    } while (!check(deadline));
    if (err) return storage_cancelled() ? SD_ERR_CANCELLED : err;
    err = expect_r1(r1, 1);
    if (err) return err;

    err = command(8, 0x1aa, deadline, &r1);
    bool v2 = !err && r1 == 1;
    if (!err && v2 && (response32() & 0xfffu) != 0x1aa) err = SD_ERR_UNSUPPORTED;
    if (!err && !v2 && r1 != 5) err = SD_ERR_PROTOCOL;
    release_card();
    if (err) return err;
    do {
        err = short_command(55, 0, deadline, &r1);
        if (!err) err = expect_r1(r1, 1);
        if (err) return err;
        err = short_command(41, v2 ? UINT32_C(1) << 30 : 0, deadline, &r1);
        if (!err && r1 != 1) err = expect_r1(r1, 0);
        if (err) return err;
    } while (r1 != 0);

    err = command(58, 0, deadline, &r1);
    if (!err) err = expect_r1(r1, 0);
    uint32_t ocr = err ? 0 : response32();
    release_card();
    if (err) return err;
    if (!(ocr & 0x80000000u)) return SD_ERR_PROTOCOL;
    if (!(ocr & 0x00300000u)) return SD_ERR_UNSUPPORTED; /* 3.2-3.4 V */
    bool hc = v2 && (ocr & 0x40000000u);
    if (!hc) {
        err = short_command(16, 512, deadline, &r1);
        if (!err) err = expect_r1(r1, 0);
        if (err) return err;
    }

    uint8_t csd[16];
    err = command(9, 0, deadline, &r1);
    if (!err) err = expect_r1(r1, 0);
    if (!err) err = read_block(csd, sizeof(csd), deadline);
    release_card();
    if (!err) err = decode_csd(csd, hc, &sectors);
    if (!err) block_addressed = hc;
    return err;
}

static uint8_t validate(uint32_t lba, const void *buffer)
{
    if (!buffer) return SD_ERR_ARGUMENT;
    if (!sectors) return SD_ERR_NOT_READY;
    return lba < sectors ? SD_OK : SD_ERR_RANGE;
}

static uint8_t finish(uint8_t err)
{
    release_card();
    if (err) sd_forget();
    return err;
}

uint8_t sd_read_sector(uint32_t lba, uint8_t out[512])
{
    uint8_t err = validate(lba, out), r1;
    if (err) return err;
    uint32_t deadline = now_us() + IO_US;
    err = command(17, block_addressed ? lba : lba * 512, deadline, &r1);
    if (!err) err = expect_r1(r1, 0);
    if (!err) err = read_block(out, 512, deadline);
    return finish(err);
}

uint8_t sd_sync(void)
{
    if (!sectors) return SD_ERR_NOT_READY;
    uint8_t r1;
    /* command() waits out busy. CMD13 distinguishes missing card (all FF)
     * from ready and reports programming errors not in the data response. */
    uint32_t deadline = now_us() + IO_US;
    uint8_t err = command(13, 0, deadline, &r1);
    if (!err) err = expect_r1(r1, 0);
    if (!err && exchange(0xff) != 0) err = SD_ERR_DATA_REJECTED;
    if (!err) err = check(deadline);
    return finish(err);
}

uint8_t sd_write_sector(uint32_t lba, const uint8_t data[512])
{
    uint8_t err = validate(lba, data), r1;
    if (err) return err;
    uint32_t deadline = now_us() + IO_US;
    err = command(24, block_addressed ? lba : lba * 512, deadline, &r1);
    if (!err) err = expect_r1(r1, 0);
    if (!err) err = check(deadline);
    if (err) return finish(err);
    exchange(0xff);
    exchange(0xfe);
    /* Do not abandon a partial block on cancellation. Interrupts stay enabled. */
    for (unsigned i = 0; i < 512; ++i) exchange(data[i]);
    exchange(0xff);
    exchange(0xff);
    uint8_t token;
    err = wait_byte(deadline, false, &token);
    if (!err && (token & 31u) != 5) err = SD_ERR_DATA_REJECTED;
    if (!err) err = wait_byte(deadline, true, &token);
    err = finish(err);
    return err ? err : sd_sync();
}
