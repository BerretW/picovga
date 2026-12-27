#ifndef PICOVGA_BOARDS_PIMORONI_PGA2350_H
#define PICOVGA_BOARDS_PIMORONI_PGA2350_H

#define BOARD_NAME "PGA2350"
#define PIN_D0 0
#define PIN_D7 7
#define PIN_D_OUT0 PIN_D0
#define PIN_A0 8
#define PIN_A5 13
#define PIN_MEM_R 14
#define PIN_CS 15
#define PIN_RESET 16
#define PIN_PHI2 17

#define PIN_VGA_RED 19
#define PIN_VGA_GREEN 22
#define PIN_VGA_BLUE 25
#define PIN_VGA_LAST_COLOR 27
#define PIN_VGA_HSYNC 28
#define PIN_VGA_VSYNC 29
#define VGA_DAC_REVERSE_CHANNEL_BITS
#define PIN_AUDIO_LEFT 30
#define PIN_AUDIO_RIGHT 31
#define PIN_SD_RX 32
#define PIN_SD_CS 33
#define PIN_SD_SCK 34
#define PIN_SD_TX 35
#define SD_SPI spi0
#define VGA_PIO_GPIO_BASE 0u
#define BUS_SAMPLE_BASE 0
#define BUS_SAMPLE_BITS 18
#define BUS_ADDRESS_BITS 4
#define BUS_DMA_PREFIX_BITS 26
#define PROFILE_PIN_AVAILABLE(pin) ((pin) >= 36 && (pin) <= 46)

#endif
