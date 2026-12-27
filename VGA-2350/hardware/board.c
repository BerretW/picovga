#include "board.h"
#include "../config/board_config.h"

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"

void board_init(void)
{
    set_sys_clock_khz(SYSTEM_CLOCK_KHZ, true);

#ifdef PIN_BUS_READY
    gpio_init(PIN_BUS_READY);
    gpio_put(PIN_BUS_READY, false);
    gpio_set_dir(PIN_BUS_READY, GPIO_OUT);
    for (uint pin = PIN_D0; pin <= PIN_D7; pin++) {
        gpio_init(pin);
        gpio_disable_pulls(pin);
    }
#endif
    for (uint pin = PIN_D_OUT0; pin < PIN_D_OUT0 + 8; pin++) {
        pio_gpio_init(PIO_BUS_READ_BLOCK, pin);
        gpio_disable_pulls(pin);
#ifdef PIN_BUS_READY
        // U5 gates the host bus; its dedicated inputs must not float.
        gpio_set_oeover(pin, GPIO_OVERRIDE_HIGH);
#endif
    }
    for (uint pin = PIN_A0; pin <= PIN_A5; pin++) {
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_IN);
        gpio_disable_pulls(pin);
    }

    const uint control_pins[] = {
        PIN_MEM_R, PIN_CS, PIN_RESET, PIN_PHI2,
#ifdef PIN_MEM_W
        PIN_MEM_W,
#endif
    };
    for (uint i = 0; i < sizeof(control_pins) / sizeof(control_pins[0]); i++) {
        gpio_init(control_pins[i]);
        gpio_set_dir(control_pins[i], GPIO_IN);
        gpio_disable_pulls(control_pins[i]);
    }
}
