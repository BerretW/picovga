#ifndef TEST_HARDWARE_PIO_H
#define TEST_HARDWARE_PIO_H

#include <stdint.h>

typedef struct { volatile uint32_t rxf_putget[4][4]; } test_pio_hw;
extern test_pio_hw *const pio0;

#endif
