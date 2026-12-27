#ifndef PICOVGA_BOARDS_OLIMEX_RP2350_XXL_H
#define PICOVGA_BOARDS_OLIMEX_RP2350_XXL_H

#define BOARD_NAME "Olimex PICO2-XXL V2"

#define PIN_MEM_R 12
#define PIN_CS 13
#define PIN_MEM_W 14
#define PIN_PHI2 15
#define PIN_D0 16
#define PIN_D7 23
#define PIN_D_OUT0 0
#define PIN_A0 26
#define PIN_A5 31
#define PIN_RESET 43
#define PIN_BUS_READY 47

#define PIN_VGA_RED 32
#define PIN_VGA_GREEN 35
#define PIN_VGA_BLUE 38
#define PIN_VGA_LAST_COLOR 40
#define PIN_VGA_HSYNC 41
#define PIN_VGA_VSYNC 42
#define PIN_STATUS_LED 25
#define PIN_AUDIO_LEFT 44
#define PIN_AUDIO_RIGHT 46
#define PIN_SD_CS 9
#define PIN_SD_SCK 10
#define PIN_SD_TX 11
#define PIN_SD_RX 24
#define SD_SPI spi1

#define VGA_PIO_GPIO_BASE 16u
#define BUS_SAMPLE_BASE 12
#define BUS_SAMPLE_BITS 20
#define BUS_ADDRESS_BITS 4
#define BUS_DMA_PREFIX_BITS 26
// All GPIOs are assigned on the carrier or the XXL module.
#define PROFILE_PIN_AVAILABLE(pin) 0

#endif
