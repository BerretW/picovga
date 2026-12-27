#include "core/registers.h"
#include "core/sprites.h"
#include "core/terminal.h"
#include "config/board_config.h"
#include "hardware/audio.h"
#include "hardware/bus.h"
#include "hardware/dma.h"
#include "hardware/pio.h"

static test_pio_hw pio;
static test_dma_hw dma;
test_pio_hw *const pio0 = &pio;
test_dma_hw *const dma_hw = &dma;

void audio_init(void) {}
void audio_reset(void) {}
uint8_t audio_status(void) { return 0; }
void audio_command(uint8_t op, const uint8_t *payload, unsigned n)
{
    (void)op;
    (void)payload;
    (void)n;
}
uint8_t bus_rx_stalls(void) { return 0; }

void fake_bus_init(void)
{
    sprites_reset();
    registers_init();
    registers_enable_pio_read_cache();
}

void fake_bus_write(uint8_t reg, uint8_t value)
{
    if (reg == REG_DATA_STATUS) terminal_putchar(value);
    else registers_write(reg, value);
}

uint8_t fake_bus_read(uint8_t reg)
{
    return (uint8_t)(pio.rxf_putget[SM_BUS_READ][reg / 4] >> (8 * (3 - reg % 4)));
}

void fake_bus_reset(void)
{
    sprites_reset();
    registers_reset();
}
