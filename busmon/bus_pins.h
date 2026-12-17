#ifndef BUSMON_BUS_PINS_H
#define BUSMON_BUS_PINS_H

#include <stdint.h>

#define PIN_MEM_R 12
#define PIN_CS 13
#define PIN_RESET 14
#define PIN_PHI2 15
#define PIN_D0 16
#define PIN_A0 26

#define PIO_PIN_BASE 12
#define PIO_PIN_COUNT 20
#define PIO_SAMPLE_MASK ((1u << PIO_PIN_COUNT) - 1u)
#define BUS_GPIO_MASK \
    ((0xFu << PIN_MEM_R) | (0xFFu << PIN_D0) | (0x3Fu << PIN_A0))

static inline uint8_t bus_data(uint32_t gpio) {
    return (uint8_t)((gpio >> PIN_D0) & 0xFFu);
}

static inline uint8_t bus_address(uint32_t gpio) {
    return (uint8_t)((gpio >> PIN_A0) & 0x3Fu);
}

static inline uint8_t bus_pin(uint32_t gpio, unsigned int pin) {
    return (uint8_t)((gpio >> pin) & 1u);
}

static inline uint32_t bus_pio_sample_to_gpio(uint32_t sample) {
    return (sample & PIO_SAMPLE_MASK) << PIO_PIN_BASE;
}

#endif
