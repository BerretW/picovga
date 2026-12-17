#include <assert.h>
#include <stdint.h>
#include "../bus_pins.h"

int main(void) {
    for (unsigned int bit = 0; bit < 8; ++bit) {
        uint32_t gpio = bus_pio_sample_to_gpio(1u << (PIN_D0 + bit - PIO_PIN_BASE));
        assert(bus_data(gpio) == (1u << bit));
        assert(bus_address(gpio) == 0);
    }

    for (unsigned int bit = 0; bit < 6; ++bit) {
        uint32_t gpio = bus_pio_sample_to_gpio(1u << (PIN_A0 + bit - PIO_PIN_BASE));
        assert(bus_address(gpio) == (1u << bit));
        assert(bus_data(gpio) == 0);
    }

    const unsigned int control_pins[] = {PIN_MEM_R, PIN_CS, PIN_RESET, PIN_PHI2};
    for (unsigned int i = 0; i < sizeof(control_pins) / sizeof(control_pins[0]); ++i) {
        uint32_t gpio = bus_pio_sample_to_gpio(1u << (control_pins[i] - PIO_PIN_BASE));
        for (unsigned int j = 0; j < sizeof(control_pins) / sizeof(control_pins[0]); ++j) {
            assert(bus_pin(gpio, control_pins[j]) == (i == j));
        }
    }

    assert((bus_pio_sample_to_gpio(PIO_SAMPLE_MASK) & BUS_GPIO_MASK) == BUS_GPIO_MASK);
    assert(bus_pio_sample_to_gpio(~PIO_SAMPLE_MASK) == 0);
    return 0;
}
