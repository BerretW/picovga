#include "bus.h"

#include "../config/board_config.h"
#include "../core/registers.h"
#include "../core/sprites.h"
#include "../core/terminal.h"
#include "../core/video_memory.h"

#include "hardware/dma.h"
#include "hardware/pio.h"

#include "bus_65c02.pio.h"
#include "vga.pio.h"

static int dma_read_address = -1;
static int dma_read_data = -1;
static uint8_t rx_stalls;

uint8_t bus_rx_stalls(void) { return rx_stalls; }

_Static_assert(
    sizeof(vga_hsync_program_instructions) / sizeof(uint16_t) +
    sizeof(vga_rgb_program_instructions) / sizeof(uint16_t) +
    sizeof(bus_read_program_instructions) / sizeof(uint16_t) <=
    PIO_INSTRUCTION_COUNT,
    "VGA and bus_read PIO0 programs exceed instruction memory");
_Static_assert(
    sizeof(vga_vsync_program_instructions) / sizeof(uint16_t) +
    sizeof(bus_write_program_instructions) / sizeof(uint16_t) <=
    PIO_INSTRUCTION_COUNT,
    "VGA and bus_write PIO1 programs exceed instruction memory");

static void init_read_dma(void)
{
    int program_offset =
        pio_add_program(PIO_BUS_READ_BLOCK, &bus_read_program);
    if (program_offset < 0) {
        panic("Failed to load bus_read PIO program");
    }

    pio_sm_config read_config =
        bus_read_program_get_default_config(program_offset);
    sm_config_set_in_pins(&read_config, PIN_A0);
    sm_config_set_in_shift(&read_config, false, true, 32);
    sm_config_set_out_pins(&read_config, PIN_D0, 8);
    sm_config_set_out_shift(&read_config, true, false, 32);
    sm_config_set_jmp_pin(&read_config, PIN_CS);
    sm_config_set_clkdiv(&read_config, 1.0f);
    pio_sm_set_consecutive_pindirs(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                                   PIN_D0, 8, false);
    PIO_BUS_READ_BLOCK->input_sync_bypass |= (1u << PIN_MEM_R);
    pio_sm_init(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                program_offset, &read_config);

    volatile uint32_t *read_regs = registers_read_table();
    pio_sm_put_blocking(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                        (uint32_t)(uintptr_t)read_regs >> 5);
    pio_sm_exec(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                pio_encode_pull(false, true));
    pio_sm_exec(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                pio_encode_mov(pio_x, pio_osr));
    pio_sm_exec(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                pio_encode_mov(pio_osr, pio_null));

    dma_read_address = dma_claim_unused_channel(true);
    dma_read_data = dma_claim_unused_channel(true);

    dma_channel_config data_config =
        dma_channel_get_default_config(dma_read_data);
    channel_config_set_transfer_data_size(&data_config, DMA_SIZE_32);
    channel_config_set_read_increment(&data_config, false);
    channel_config_set_write_increment(&data_config, false);
    channel_config_set_chain_to(&data_config, dma_read_address);
    channel_config_set_high_priority(&data_config, true);
    dma_channel_configure(dma_read_data, &data_config,
                          &PIO_BUS_READ_BLOCK->txf[SM_BUS_READ],
                          read_regs, 1, false);

    dma_channel_config address_config =
        dma_channel_get_default_config(dma_read_address);
    channel_config_set_transfer_data_size(&address_config, DMA_SIZE_32);
    channel_config_set_read_increment(&address_config, false);
    channel_config_set_write_increment(&address_config, false);
    channel_config_set_dreq(
        &address_config,
        pio_get_dreq(PIO_BUS_READ_BLOCK, SM_BUS_READ, false));
    channel_config_set_high_priority(&address_config, true);
    dma_channel_configure(
        dma_read_address, &address_config,
        &dma_hw->ch[dma_read_data].al3_read_addr_trig,
        &PIO_BUS_READ_BLOCK->rxf[SM_BUS_READ], 1, true);

    pio_sm_set_enabled(PIO_BUS_READ_BLOCK, SM_BUS_READ, true);
}

static void init_write_dma(void)
{
    int program_offset =
        pio_add_program(PIO_BUS_WRITE_BLOCK, &bus_write_program);
    if (program_offset < 0) {
        panic("Failed to load bus_write PIO program");
    }

    pio_sm_config write_config =
        bus_write_program_get_default_config(program_offset);
    sm_config_set_in_pins(&write_config, PIN_D0);
    sm_config_set_jmp_pin(&write_config, PIN_CS);
    sm_config_set_in_shift(&write_config, false, true, 14);
    sm_config_set_fifo_join(&write_config, PIO_FIFO_JOIN_RX);
    sm_config_set_clkdiv(&write_config, 1.0f);
    pio_sm_init(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE,
                program_offset, &write_config);
    pio_sm_set_enabled(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE, true);
}

void bus_init(void)
{
    init_read_dma();
    init_write_dma();
}

void bus_core0_loop(void)
{
    bool in_reset = false;
    uint32_t reset_divider = 0;

    while (true) {
        registers_poll_vram_dma_increment(dma_read_data);
        uint32_t stalled = 1u << (PIO_FDEBUG_RXSTALL_LSB + SM_BUS_WRITE);
        if (PIO_BUS_WRITE_BLOCK->fdebug & stalled) {
            PIO_BUS_WRITE_BLOCK->fdebug = stalled;
            if (rx_stalls < UINT8_MAX) ++rx_stalls;
        }
        registers_poll_graphics();

        if (!(PIO_BUS_WRITE_BLOCK->fstat &
              (1u << (PIO_FSTAT_RXEMPTY_LSB + SM_BUS_WRITE)))) {
            uint32_t raw =
                PIO_BUS_WRITE_BLOCK->rxf[SM_BUS_WRITE];
            if ((raw & (1u << PIN_MEM_W)) != 0u ||
                (raw & (1u << PIN_CS)) != 0u ||
                (raw & (1u << PIN_MEM_R)) == 0u) {
                continue;
            }
            uint8_t data = raw & 0xFFu;
            uint8_t register_id = (raw >> 8) & 0x07u;

            if (register_id == REG_DATA_STATUS) {
                terminal_putchar(data);
            } else {
                registers_write(register_id, data);
            }
            continue;
        }

        if ((++reset_divider & 0x3Fu) == 0u) {
            if (!gpio_get(PIN_RESET)) {
                if (!in_reset) {
                    in_reset = true;
                    sprites_reset();
                    video_memory_reset_glyphs();
                    registers_reset();
                    rx_stalls = 0;
                }
            } else {
                in_reset = false;
            }
        }
    }
}
