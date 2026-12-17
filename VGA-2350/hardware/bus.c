#include "bus.h"

#include "../config/board_config.h"
#include "../core/registers.h"
#include "../core/sprites.h"
#include "../core/terminal.h"
#include "../core/video_memory.h"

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

void bus_init(void)
{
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
