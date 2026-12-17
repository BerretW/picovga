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

_Static_assert(PIN_MEM_R - BUS_SAMPLE_BASE == BUS_RAW_MEM_R_BIT &&
               PIN_CS - BUS_SAMPLE_BASE == BUS_RAW_CS_BIT &&
               PIN_RESET - BUS_SAMPLE_BASE == BUS_RAW_RESET_BIT &&
               PIN_PHI2 - BUS_SAMPLE_BASE == BUS_RAW_PHI2_BIT &&
               PIN_D0 - BUS_SAMPLE_BASE == BUS_RAW_DATA_SHIFT &&
               PIN_A0 - BUS_SAMPLE_BASE == BUS_RAW_ADDRESS_SHIFT,
               "Bus capture layout does not match the decoder");

static uint write_offset;
static int dma_read_data = -1;

_Static_assert(
    sizeof(bus_read_program_instructions) / sizeof(uint16_t) +
    sizeof(bus_write_program_instructions) / sizeof(uint16_t) <=
    PIO_INSTRUCTION_COUNT,
    "Bus PIO programs exceed instruction memory");

static void init_read(void)
{
    uint offset = pio_add_program(PIO_BUS_READ_BLOCK, &bus_read_program);
    pio_sm_config config = bus_read_program_get_default_config(offset);
    sm_config_set_in_pins(&config, BUS_SAMPLE_BASE);
    sm_config_set_in_shift(&config, false, true, 32);
    sm_config_set_out_pins(&config, PIN_D0, 8);
    sm_config_set_out_shift(&config, true, false, 32);
    sm_config_set_jmp_pin(&config, PIN_PHI2);
    sm_config_set_mov_status(&config, STATUS_TX_LESSTHAN, 1);
    pio_sm_set_consecutive_pindirs(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                                   PIN_D0, 8, false);
    pio_sm_init(PIO_BUS_READ_BLOCK, SM_BUS_READ, offset, &config);

    volatile uint32_t *read_regs = registers_read_table();
    pio_sm_put_blocking(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                        (uint32_t)(uintptr_t)read_regs >> 5);
    pio_sm_exec(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                pio_encode_pull(false, true));
    pio_sm_exec(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                pio_encode_mov(pio_x, pio_osr));
    pio_sm_exec(PIO_BUS_READ_BLOCK, SM_BUS_READ,
                pio_encode_mov(pio_osr, pio_null));

    int dma_read_address = dma_claim_unused_channel(true);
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

    pio_sm_set_enabled(PIO_BUS_READ_BLOCK, SM_BUS_READ, true);
}

void bus_init(void)
{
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

void bus_core0_loop(void)
{
    bool in_reset = false;

    while (true) {
        registers_poll_vram_dma_increment(dma_read_data);
        if (!gpio_get(PIN_RESET)) {
            if (!in_reset) {
                in_reset = true;
                pio_sm_set_enabled(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE, false);
                pio_sm_clear_fifos(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE);
                sprites_reset();
                video_memory_reset_glyphs();
                registers_reset();
            }
            continue;
        } else if (in_reset) {
            in_reset = false;
            pio_sm_restart(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE);
            pio_sm_exec(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE,
                        pio_encode_jmp(write_offset));
            pio_sm_set_enabled(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE, true);
        }

        if (!pio_sm_is_rx_fifo_empty(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE)) {
            uint32_t raw = pio_sm_get(PIO_BUS_WRITE_BLOCK, SM_BUS_WRITE);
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
        }
    }
}
