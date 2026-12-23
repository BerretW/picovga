/* Native: cc -std=c11 -Wall -Wextra -o sd_spi_test sd_spi_test.c */
#include <assert.h>
#include <string.h>
#define SD_SPI_NATIVE_TEST
#include "../hardware/sd_spi.c"

/* Wire transcript: check every transmitted byte and CS level and feed the
 * corresponding card response. An optional busy tail lasts until timeout. */
static struct { bool cs; uint8_t tx, rx; } wire[2400];
static unsigned used, pos, cancel_pos;
static bool cs, busy_tail, script_cs;
static uint32_t ticks;

static void init_pins(void) { assert(!cs); }
static void select_card(bool selected) { cs = selected; }
static uint32_t now_us(void) { return ticks; }
bool storage_cancelled(void) { return pos >= cancel_pos; }

static uint8_t exchange(uint8_t tx)
{
    ticks += 21;
    if (busy_tail && pos + 1 == used && cs) {
        assert(tx == 0xff);
        return 0;
    }
    assert(pos < used && wire[pos].cs == cs && wire[pos].tx == tx);
    return wire[pos++].rx;
}

static void emit(unsigned tx, unsigned rx)
{
    assert(used < sizeof(wire) / sizeof(wire[0]));
    wire[used].cs = script_cs;
    wire[used].tx = (uint8_t)tx;
    wire[used++].rx = (uint8_t)rx;
}

static void rx(unsigned value) { emit(0xff, value); }

static void end_cmd(void)
{
    script_cs = false;
    rx(0xff);
}

static void cmd(unsigned index, uint32_t arg, uint8_t reply)
{
    script_cs = true;
    rx(0xff);
    emit(0x40 | index, 0xff);
    emit(arg >> 24, 0xff);
    emit(arg >> 16, 0xff);
    emit(arg >> 8, 0xff);
    emit(arg, 0xff);
    emit(index == 0 ? 0x95 : index == 8 ? 0x87 : 0xff, 0xff);
    rx(0xff); /* delayed R1 */
    rx(reply);
}

static void checked(void)
{
    assert(pos == used && !cs);
    pos = used = 0;
    busy_tail = false;
    cancel_pos = UINT32_MAX;
}

static void probe_prefix(bool v2)
{
    for (unsigned i = 0; i < 10; ++i) rx(0xff);
    cmd(0, 0, 1);
    end_cmd();
    cmd(8, 0x1aa, v2 ? 1 : 5);
}

static void probe(bool v2, bool hc, unsigned csd_size)
{
    probe_prefix(v2);
    if (v2) { rx(0); rx(0); rx(1); rx(0xaa); }
    end_cmd();
    for (unsigned i = 0; i < 2; ++i) {
        cmd(55, 0, 1);
        end_cmd();
        cmd(41, v2 ? 0x40000000u : 0, (uint8_t)(1 - i));
        end_cmd();
    }
    cmd(58, 0, 0);
    rx(hc ? 0xc0 : 0x80); rx(0x30); rx(0); rx(0);
    end_cmd();
    if (!hc) { cmd(16, 512, 0); end_cmd(); }
    cmd(9, 0, 0);
    rx(0xff); rx(0xfe);
    uint8_t csd[16] = {0};
    if (hc) {
        csd[0] = 0x40;
        csd[7] = (uint8_t)(csd_size >> 16);
        csd[8] = (uint8_t)(csd_size >> 8);
        csd[9] = (uint8_t)csd_size;
    } else {
        csd[5] = 10; /* READ_BL_LEN=10, C_SIZE=0x123, C_SIZE_MULT=5 */
        csd[7] = 0x48; csd[8] = 0xc0; csd[9] = 2; csd[10] = 0x80;
    }
    for (unsigned i = 0; i < 16; ++i) rx(csd[i]);
    rx(0); rx(0);
    end_cmd();
}

static void write_script(uint32_t arg, const uint8_t *data, bool reject)
{
    cmd(24, arg, 0);
    rx(0xff);
    emit(0xfe, 0xff);
    for (unsigned i = 0; i < 512; ++i) emit(data[i], 0xff);
    rx(0xff); rx(0xff);
    rx(0xff); rx(reject ? 0x0d : 0xe5);
}

static void exercise(bool v2, bool hc)
{
    probe(v2, hc, 0x12345);
    assert(sd_probe() == SD_OK);
    uint32_t count = hc ? 0x12346u * 1024 : 0x124u * 256;
    assert(sd_sector_count() == count);
    checked();
    uint8_t data[512], out[512];
    assert(sd_read_sector(count, out) == SD_ERR_RANGE);
    assert(sd_write_sector(UINT32_MAX, data) == SD_ERR_RANGE);
    uint32_t lba = count - 1, arg = hc ? lba : lba * 512;
    cmd(17, arg, 0);
    rx(0xff); rx(0xfe);
    for (unsigned i = 0; i < 512; ++i) {
        data[i] = (uint8_t)(i ^ (i >> 4));
        rx(data[i]);
    }
    rx(0x12); rx(0x34);
    end_cmd();
    assert(sd_read_sector(lba, out) == SD_OK && !memcmp(out, data, 512));
    checked();
    write_script(arg, data, false);
    rx(0); rx(0); rx(0xff);
    end_cmd();
    cmd(13, 0, 0); rx(0); end_cmd();
    assert(sd_write_sector(lba, data) == SD_OK);
    checked();
    write_script(arg, data, true);
    end_cmd();
    assert(sd_write_sector(lba, data) == SD_ERR_DATA_REJECTED);
    assert(!sd_sector_count() && sd_sync() == SD_ERR_NOT_READY);
    checked();
}

int main(void)
{
    checked();
    exercise(false, false);
    exercise(true, false);
    exercise(true, true);

    probe_prefix(true);
    rx(0); rx(0); rx(2); rx(0xaa); end_cmd();
    assert(sd_probe() == SD_ERR_UNSUPPORTED && !sd_sector_count());
    checked();
    probe(true, true, 0x3fffff); /* exact 2^32 sectors cannot be represented */
    assert(sd_probe() == SD_ERR_UNSUPPORTED && !sd_sector_count());
    checked();

    uint8_t data[512] = {0};
    probe(true, true, 10);
    assert(sd_probe() == SD_OK);
    checked();
    write_script(0, data, false);
    end_cmd();
    busy_tail = true;
    ticks = UINT32_MAX - 20000; /* programming timeout across timer rollover */
    assert(sd_write_sector(0, data) == SD_ERR_TIMEOUT && !sd_sector_count());
    checked();

    probe(true, true, 10);
    assert(sd_probe() == SD_OK);
    checked();
    cmd(17, 0, 0);
    rx(0xff); rx(0xff);
    cancel_pos = used;
    end_cmd();
    assert(sd_read_sector(0, data) == SD_ERR_CANCELLED && !sd_sector_count());
    checked();

    probe(true, true, 10);
    assert(sd_probe() == SD_OK);
    checked();
    cmd(13, 0, 0xff);
    for (unsigned i = 0; i < 6; ++i) rx(0xff); /* card removed: no R1 */
    end_cmd();
    assert(sd_sync() == SD_ERR_TIMEOUT && !sd_sector_count());
    checked();
    return 0;
}
