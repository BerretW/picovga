#include "board.h"
#include "../config/board_config.h"

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "hardware/pio.h"
#include "hardware/gpio.h"

void board_init(void)
{
    vreg_set_voltage(CORE_VOLTAGE);
    sleep_ms(1);
    set_sys_clock_khz(SYSTEM_CLOCK_KHZ, true);

    for (uint pin = PIN_D0; pin <= PIN_D7; pin++) {
        pio_gpio_init(PIO_BUS_READ_BLOCK, pin);
        gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_DEFAULT);
        gpio_pull_down(pin);
    }
    for (uint pin = PIN_A0; pin <= PIN_A2; pin++) {
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_IN);
        gpio_pull_down(pin);
    }

    const uint control_pins[] = {PIN_MEM_R, PIN_CS, PIN_MEM_W, PIN_RESET};
    for (uint i = 0; i < 4u; i++) {
        gpio_init(control_pins[i]);
        gpio_set_dir(control_pins[i], GPIO_IN);
        gpio_pull_up(control_pins[i]);
    }
}
