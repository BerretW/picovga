#ifndef PICOVGA_BOARDS_OLIMEX_RP2350_XXL_H
#define PICOVGA_BOARDS_OLIMEX_RP2350_XXL_H

#define BOARD_NAME "Olimex PICO2-XXL"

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

#define VGA_PIO_GPIO_BASE 16u
#define BUS_SAMPLE_BASE 12
#define BUS_SAMPLE_BITS 20
#define BUS_ADDRESS_BITS 3
#define BUS_DMA_PREFIX_BITS 27
#define PROFILE_PIN_AVAILABLE(pin) ((pin) <= 7 || (pin) >= 43)

#endif
