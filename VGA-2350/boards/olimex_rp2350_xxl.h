#ifndef PICOVGA_BOARDS_OLIMEX_RP2350_XXL_H
#define PICOVGA_BOARDS_OLIMEX_RP2350_XXL_H

#include "pico/stdlib.h"

#define BOARD_NAME "Olimex PICO2-XXL"
#define SYSTEM_CLOCK_KHZ 252000u

#define PIN_MEM_R 12
#define PIN_CS 13
#define PIN_RESET 14
#define PIN_PHI2 15
#define PIN_D0 16
#define PIN_D7 23
#define PIN_A0 26
#define PIN_A5 31

#define PIN_VGA_RED 32
#define PIN_VGA_GREEN 35
#define PIN_VGA_BLUE 38
#define PIN_VGA_LAST_COLOR 40
#define PIN_VGA_HSYNC 41
#define PIN_VGA_VSYNC 42
#define PIN_STATUS_LED 25

#define PIO_VGA_BLOCK pio1
#define PIO_VSYNC_BLOCK pio2
#define PIO_BUS_WRITE_BLOCK pio0
#define PIO_BUS_READ_BLOCK pio0
#define SM_BUS_WRITE 0
#define SM_BUS_READ 1
#define SM_VGA_HSYNC 0
#define SM_VGA_RGB 1
#define SM_VGA_VSYNC 0
#define VGA_PIO_GPIO_BASE 16u
#define VGA_PIXEL_CLOCK_HZ 25200000u
#define BUS_SAMPLE_BASE 12u
#define BUS_SAMPLE_BITS 20u

_Static_assert(PIN_VGA_GREEN == PIN_VGA_RED + 3 &&
               PIN_VGA_BLUE == PIN_VGA_GREEN + 3 &&
               PIN_VGA_LAST_COLOR == PIN_VGA_BLUE + 2,
               "VGA requires three contiguous GPIOs per color");
_Static_assert(PIN_VGA_HSYNC == PIN_VGA_LAST_COLOR + 1 &&
               PIN_VGA_VSYNC == PIN_VGA_HSYNC + 1,
               "VGA sync pins do not match the PIO program");

#endif
