#include "board.h"
#include "../config/board_config.h"

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"

void board_init(void)
{
    set_sys_clock_khz(SYSTEM_CLOCK_KHZ, true);

    for (uint pin = PIN_D0; pin <= PIN_D7; pin++) {
        pio_gpio_init(PIO_BUS_READ_BLOCK, pin);
        gpio_disable_pulls(pin);
    }
    for (uint pin = PIN_A0; pin <= PIN_A5; pin++) {
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_IN);
        gpio_disable_pulls(pin);
    }

    const uint control_pins[] = {PIN_MEM_R, PIN_CS, PIN_RESET, PIN_PHI2};
    for (uint i = 0; i < 4u; i++) {
        gpio_init(control_pins[i]);
        gpio_set_dir(control_pins[i], GPIO_IN);
        gpio_disable_pulls(control_pins[i]);
    }
}
