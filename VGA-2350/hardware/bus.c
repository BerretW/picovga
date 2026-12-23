#include "bus.h"

#include "../config/board_config.h"
#include "../core/registers.h"
#include "../core/sprites.h"
#include "../core/terminal.h"
#include "../core/video_memory.h"

#include "hardware/dma.h"
#include "hardware/pio.h"
#include "bus_65c02.pio.h"
#include "bus_sample.h"
#ifdef PICOVGA_PGA2350
#include "../core/storage.h"
#include "hardware/irq.h"
static uint8_t rx_stalls;
#ifndef PICOVGA_IGNORE_BUS_RESET
static volatile bool reset_pulse;
#endif

uint8_t bus_rx_stalls(void) { return rx_stalls; }
#endif

_Static_assert(PIN_CS == PIN_MEM_R + 1 && PIN_D7 == PIN_D0 + 7 &&
               PIN_A5 == PIN_A0 + 5, "Unexpected PIO bus layout");

static uint write_offset;
#if defined(PICOVGA_READ_DIAGNOSTIC) || defined(PICOVGA_DMA_DIAGNOSTIC)
static int dma_read_data = -1;
#endif
#ifdef PICOVGA_DMA_DIAGNOSTIC
static int dma_read_address = -1;
#endif

#if defined(PICOVGA_READ_DIAGNOSTIC) || defined(PICOVGA_DMA_DIAGNOSTIC)
#define DIAGNOSTIC_ROW ((TEXT_ROWS - 1u) * TEXT_COLUMNS)

static void diagnostic_init(void)
{
#ifdef PICOVGA_READ_DIAGNOSTIC
    const char text[] = "SAMP=0 OUT=0 LATE=0";
#else
    const char text[] = "OUT=0 A=0 D=0 I=- B=- ERR=0 L=0 C=00";
#endif
    for (uint i = 0; i < sizeof(text) - 1u; ++i) {
        video_memory_set_character(DIAGNOSTIC_ROW + i, text[i]);
        video_memory_set_attribute(DIAGNOSTIC_ROW + i, 0x07u);
    }
}

static void diagnostic_poll(void)
{
#ifdef PICOVGA_READ_DIAGNOSTIC
    static bool early_seen;
    static bool output_seen;
    if (!early_seen && pio_interrupt_get(PIO_BUS_READ_BLOCK, 0)) {
        early_seen = true;
        video_memory_set_character(DIAGNOSTIC_ROW + 5u, '1');
    }
    if (!output_seen && pio_interrupt_get(PIO_BUS_READ_BLOCK, 1)) {
        output_seen = true;
        video_memory_set_character(DIAGNOSTIC_ROW + 11u, '1');
    }
#else
    static bool color_initialized;
    static uint8_t last_color;
    static const char hex[] = "0123456789ABCDEF";
    volatile uint32_t *read_regs = registers_read_table();
    uint8_t color = (uint8_t)read_regs[REG_COLOR];
    if (!color_initialized || color != last_color) {
        color_initialized = true;
        last_color = color;
        video_memory_set_character(DIAGNOSTIC_ROW + 34u, hex[color >> 4]);
        video_memory_set_character(DIAGNOSTIC_ROW + 35u, hex[color & 0x0fu]);
    }
    if (pio_interrupt_get(PIO_BUS_READ_BLOCK, 0)) {
        video_memory_set_character(DIAGNOSTIC_ROW + 4u, '1');
    }
    if (dma_hw->intr & (1u << dma_read_address)) {
        video_memory_set_character(DIAGNOSTIC_ROW + 8u, '1');
    }
    if (dma_hw->intr & (1u << dma_read_data)) {
        uintptr_t address = dma_hw->ch[dma_read_data].read_addr;
        video_memory_set_character(DIAGNOSTIC_ROW + 12u, '1');
        video_memory_set_character(DIAGNOSTIC_ROW + 16u,
                                   hex[(address >> 2) & (REGISTER_COUNT - 1u)]);
        video_memory_set_character(DIAGNOSTIC_ROW + 20u,
                                   (address & ~(uintptr_t)(sizeof(uint32_t) * REGISTER_COUNT - 1u)) ==
                                   (uintptr_t)read_regs ? '1' : '0');
    }
    if ((dma_hw->ch[dma_read_data].ctrl_trig |
         dma_hw->ch[dma_read_address].ctrl_trig) & DMA_CH0_CTRL_TRIG_AHB_ERROR_BITS) {
        video_memory_set_character(DIAGNOSTIC_ROW + 26u, '1');
    }
#endif
}

static void diagnostic_observe_sample(uint32_t raw)
{
    const uint32_t mask = (1u << BUS_RAW_MEM_R_BIT) |
                          (1u << BUS_RAW_CS_BIT) |
                          (1u << BUS_RAW_RESET_BIT) |
                          (1u << BUS_RAW_PHI2_BIT);
    const uint32_t read = (1u << BUS_RAW_RESET_BIT) |
                          (1u << BUS_RAW_PHI2_BIT);
    if ((raw & mask) == read) {
#ifdef PICOVGA_READ_DIAGNOSTIC
        video_memory_set_character(DIAGNOSTIC_ROW + 18u, '1');
#else
        video_memory_set_character(DIAGNOSTIC_ROW + 30u, '1');
#endif
    }
}
#endif

_Static_assert(sizeof(bus_read16_program_instructions) / sizeof(uint16_t) +
               sizeof(bus_write_program_instructions) / sizeof(uint16_t) <= PIO_INSTRUCTION_COUNT,
               "16-port bus programs exceed instruction memory");
_Static_assert(
    sizeof(bus_read_program_instructions) / sizeof(uint16_t) +
    sizeof(bus_write_program_instructions) / sizeof(uint16_t) <=
    PIO_INSTRUCTION_COUNT,
    "Bus PIO programs exceed instruction memory");
_Static_assert(
    sizeof(bus_read_diagnostic_program_instructions) / sizeof(uint16_t) +
    sizeof(bus_write_program_instructions) / sizeof(uint16_t) <=
    PIO_INSTRUCTION_COUNT,
    "Diagnostic bus PIO programs exceed instruction memory");
_Static_assert(
    sizeof(bus_read_dma_diagnostic_program_instructions) / sizeof(uint16_t) +
    sizeof(bus_write_program_instructions) / sizeof(uint16_t) <=
    PIO_INSTRUCTION_COUNT,
    "DMA diagnostic PIO programs exceed instruction memory");

static void init_read(void)
{
    uint entry = 0;
#ifdef PICOVGA_READ_DIAGNOSTIC
    uint offset = pio_add_program(PIO_BUS_READ_BLOCK, &bus_read_diagnostic_program);
    pio_sm_config config = bus_read_diagnostic_program_get_default_config(offset);
#elif defined(PICOVGA_DMA_DIAGNOSTIC)
    uint offset = pio_add_program(PIO_BUS_READ_BLOCK, &bus_read_dma_diagnostic_program);
    pio_sm_config config = bus_read_dma_diagnostic_program_get_default_config(offset);
#elif defined(PICOVGA_PGA2350)
    uint offset = pio_add_program(PIO_BUS_READ_BLOCK, &bus_read16_program);
    pio_sm_config config = bus_read16_program_get_default_config(offset);
    entry = bus_read16_wrap_target;
#else
    uint offset = pio_add_program(PIO_BUS_READ_BLOCK, &bus_read_program);
    pio_sm_config config = bus_read_program_get_default_config(offset);
#endif
#ifdef PICOVGA_DMA_DIAGNOSTIC
    sm_config_set_in_pins(&config, PIN_A0);
#else
    sm_config_set_in_pins(&config, PIN_MEM_R);
#endif
#if defined(PICOVGA_READ_DIAGNOSTIC) || defined(PICOVGA_DMA_DIAGNOSTIC)
    sm_config_set_in_shift(&config, false, true, 32);
#endif
    sm_config_set_out_pins(&config, PIN_D0, 8);
    sm_config_set_out_shift(&config, true, false, 32);
#ifdef PICOVGA_READ_DIAGNOSTIC
    sm_config_set_jmp_pin(&config, PIN_PHI2);
#else
    sm_config_set_jmp_pin(&config, PIN_MEM_R);
#endif
    sm_config_set_mov_status(&config, STATUS_TX_LESSTHAN, 1);
    if (pio_sm_set_consecutive_pindirs(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                                        PIN_D0, 8, false) != PICO_OK ||
        pio_sm_init(PIO_BUS_READ_BLOCK, SM_BUS_READ, offset + entry, &config) != PICO_OK) {
        panic("Failed to initialize bus read PIO");
    }

#ifdef PICOVGA_READ_DIAGNOSTIC
    pio_sm_put_blocking(PIO_BUS_READ_BLOCK, SM_BUS_READ, 0xFF05u);
#elif defined(PICOVGA_DMA_DIAGNOSTIC)
    volatile uint32_t *read_regs = registers_read_table();
    pio_sm_put_blocking(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                        (uint32_t)(uintptr_t)read_regs >> (BUS_ADDRESS_BITS + 2));
#else
    registers_enable_pio_read_cache();
#endif
#if defined(PICOVGA_READ_DIAGNOSTIC) || defined(PICOVGA_DMA_DIAGNOSTIC)
    pio_sm_exec(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                pio_encode_pull(false, true));
    pio_sm_exec(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                pio_encode_mov(pio_x, pio_osr));
    pio_sm_exec(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                pio_encode_mov(pio_osr, pio_null));
#endif

#ifdef PICOVGA_DMA_DIAGNOSTIC
    dma_read_address = dma_claim_unused_channel(true);
    dma_read_data = dma_claim_unused_channel(true);

    dma_channel_config data_config = dma_channel_get_default_config(dma_read_data);
    channel_config_set_transfer_data_size(&data_config, DMA_SIZE_32);
    channel_config_set_read_increment(&data_config, false);
    channel_config_set_write_increment(&data_config, false);
    channel_config_set_chain_to(&data_config, dma_read_address);
    channel_config_set_high_priority(&data_config, true);
    dma_channel_configure(dma_read_data, &data_config,
                          &PIO_BUS_READ_BLOCK->txf[SM_BUS_READ],
                          read_regs, 1, false);

    dma_channel_config address_config = dma_channel_get_default_config(dma_read_address);
    channel_config_set_transfer_data_size(&address_config, DMA_SIZE_32);
    channel_config_set_read_increment(&address_config, false);
    channel_config_set_write_increment(&address_config, false);
    channel_config_set_dreq(&address_config,
                            pio_get_dreq(PIO_BUS_READ_BLOCK, SM_BUS_READ, false));
    channel_config_set_high_priority(&address_config, true);
    dma_channel_configure(dma_read_address, &address_config,
                          &dma_hw->ch[dma_read_data].al3_read_addr_trig,
                          &PIO_BUS_READ_BLOCK->rxf[SM_BUS_READ], 1, true);
#endif

    pio_sm_set_enabled(PIO_BUS_READ_BLOCK, SM_BUS_READ, true);
}

void bus_init(void)
{
#if defined(PICOVGA_READ_DIAGNOSTIC) || defined(PICOVGA_DMA_DIAGNOSTIC)
    diagnostic_init();
#endif
    init_read();
    write_offset = pio_add_program(PIO_BUS_WRITE_BLOCK, &bus_write_program);
    pio_sm_config config = bus_write_program_get_default_config(write_offset);
    sm_config_set_in_pins(&config, BUS_SAMPLE_BASE);
    sm_config_set_jmp_pin(&config, PIN_CS);
    sm_config_set_in_shift(&config, false, true, BUS_SAMPLE_BITS);
    sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_RX);
    pio_sm_init(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE, write_offset, &config);
    pio_sm_set_enabled(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE, true);
}

static void bus_service(void)
{
#ifndef PICOVGA_IGNORE_BUS_RESET
    static bool in_reset;
#endif

    for (unsigned batch = 0; batch < 8; ++batch) {
#ifdef PICOVGA_PGA2350
        uint32_t stalled = 1u << (PIO_FDEBUG_RXSTALL_LSB + SM_BUS_WRITE);
        if (PIO_BUS_WRITE_BLOCK->fdebug & stalled) {
            PIO_BUS_WRITE_BLOCK->fdebug = stalled;
            if (rx_stalls < UINT8_MAX) ++rx_stalls;
        }
        registers_poll_graphics();
#endif
#if defined(PICOVGA_READ_DIAGNOSTIC) || defined(PICOVGA_DMA_DIAGNOSTIC)
        diagnostic_poll();
#endif
#if defined(PICOVGA_READ_DIAGNOSTIC) || defined(PICOVGA_DMA_DIAGNOSTIC)
        registers_poll_vram_dma_increment(dma_read_data);
#else
        if (pio_interrupt_get(PIO_BUS_READ_BLOCK, 0)) {
            pio_interrupt_clear(PIO_BUS_READ_BLOCK, 0);
            registers_advance_vram_read();
        }
#endif
#ifndef PICOVGA_IGNORE_BUS_RESET
        bool reset = !gpio_get(PIN_RESET);
#ifdef PICOVGA_PGA2350
        if (reset_pulse) {
            reset_pulse = false;
            reset = true;
        }
#endif
        if (reset) {
            if (!in_reset) {
                in_reset = true;
                pio_sm_set_enabled(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE, false);
                pio_sm_clear_fifos(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE);
                sprites_reset();
                video_memory_reset_glyphs();
                registers_reset();
#ifdef PICOVGA_PGA2350
                rx_stalls = 0;
#endif
            }
            return;
        } else if (in_reset) {
            in_reset = false;
            pio_sm_restart(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE);
            pio_sm_exec(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE,
                        pio_encode_jmp(write_offset));
            pio_sm_set_enabled(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE, true);
        }
#endif

        if (!pio_sm_is_rx_fifo_empty(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE)) {
            uint32_t raw = pio_sm_get(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE);
#if defined(PICOVGA_READ_DIAGNOSTIC) || defined(PICOVGA_DMA_DIAGNOSTIC)
            diagnostic_observe_sample(raw);
#endif
            uint8_t data;
            uint8_t register_id;
            if (!bus_decode_write(raw, &data, &register_id)) {
                continue;
            }

            if (register_id == REG_DATA_STATUS) {
                terminal_putchar(data);
            } else {
                registers_write(register_id, data);
            }
        } else return;
    }
}

#ifdef PICOVGA_PGA2350
#ifndef PICOVGA_IGNORE_BUS_RESET
static void reset_edge(uint gpio, uint32_t events)
{
    (void)gpio;
    if (events & GPIO_IRQ_EDGE_FALL) reset_pulse = true;
    irq_set_pending(PIO0_IRQ_0);
}
#endif
#endif

void bus_core0_loop(void)
{
#ifdef PICOVGA_PGA2350
    // The preemptible foreground owns all FatFs/SPI operations. Only this
    // IRQ consumes bus transactions, including while the card is busy.
    irq_set_exclusive_handler(PIO0_IRQ_0, bus_service);
    irq_set_priority(PIO0_IRQ_0, 0x40);
    pio_set_irq0_source_enabled(PIO_BUS_WRITE_BLOCK, pis_sm0_rx_fifo_not_empty + SM_BUS_WRITE, true);
#if !defined(PICOVGA_READ_DIAGNOSTIC) && !defined(PICOVGA_DMA_DIAGNOSTIC)
    pio_set_irq0_source_enabled(PIO_BUS_READ_BLOCK, pis_interrupt0, true);
#endif
    irq_set_enabled(PIO0_IRQ_0, true);
#ifndef PICOVGA_IGNORE_BUS_RESET
    gpio_set_irq_enabled_with_callback(PIN_RESET, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE,
                                       true, reset_edge);
#endif
    while (true) {
        irq_set_pending(PIO0_IRQ_0);
        storage_poll();
    }
#else
    while (true) bus_service();
#endif
}
