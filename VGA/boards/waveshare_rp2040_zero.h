#ifndef PICOVGA_BOARDS_WAVESHARE_RP2040_ZERO_H
#define PICOVGA_BOARDS_WAVESHARE_RP2040_ZERO_H

#include "pico/stdlib.h"
#include "hardware/vreg.h"

#define BOARD_NAME "Waveshare RP2040-Zero"
#define PROCESSOR_TYPE "RP2040"
#define PLATFORM_TYPE "RP2040-Zero"
#define SYSTEM_CLOCK_KHZ 252000u
#define CORE_VOLTAGE VREG_VOLTAGE_1_15

#define PIN_D0 0
#define PIN_D1 1
#define PIN_D2 2
#define PIN_D3 3
#define PIN_D4 4
#define PIN_D5 5
#define PIN_D6 6
#define PIN_D7 7

#define PIN_A0 8
#define PIN_A1 9
#define PIN_A2 10

#define PIN_MEM_R 11
#define PIN_CS 12
#define PIN_MEM_W 13
#define PIN_RESET 29

#define PIN_VGA_HSYNC 14
#define PIN_VGA_VSYNC 15

#define PIN_VGA_RED 26
#define PIN_VGA_GREEN 27
#define PIN_VGA_BLUE 28

#define PIN_STATUS_LED 16

#define PIO_VGA_BLOCK pio0
#define PIO_BUS_READ_BLOCK pio0
#define PIO_BUS_WRITE_BLOCK pio1
#define PIO_STATUS_LED_BLOCK pio0

#define SM_VGA_HSYNC 0
#define SM_VGA_VSYNC 1
#define SM_VGA_RGB 2
#define SM_BUS_READ 1
#define SM_BUS_WRITE 0

#define CONTROL_ACTIVE_LOW 0
#define DATA_BUS_PULL GPIO_PULL_DOWN
#define ADDRESS_BUS_PULL GPIO_PULL_DOWN
#define CONTROL_BUS_PULL GPIO_PULL_UP
#define GPIO_DRIVE_STRENGTH_DEFAULT GPIO_DRIVE_STRENGTH_4MA

#define STATUS_LED_PWM_FREQUENCY_HZ 800000u
#define STATUS_LED_ZERO_PERCENT 30u
#define STATUS_LED_ONE_PERCENT 60u
#define STATUS_LED_COLOR_BITS 24u
#define STATUS_LED_FRAME_WORDS 25u

_Static_assert(PIN_D1 == PIN_D0 + 1 && PIN_D2 == PIN_D0 + 2 &&
               PIN_D3 == PIN_D0 + 3 && PIN_D4 == PIN_D0 + 4 &&
               PIN_D5 == PIN_D0 + 5 && PIN_D6 == PIN_D0 + 6 &&
               PIN_D7 == PIN_D0 + 7,
               "Current PIO bus implementation requires contiguous D0-D7 pins");
_Static_assert(PIN_A1 == PIN_A0 + 1 && PIN_A2 == PIN_A0 + 2,
               "Current PIO bus implementation requires contiguous A0-A2 pins");
_Static_assert(PIN_VGA_GREEN == PIN_VGA_RED + 1 &&
               PIN_VGA_BLUE == PIN_VGA_RED + 2,
               "Current PIO VGA implementation requires contiguous RGB pins");
_Static_assert(PIN_VGA_HSYNC != PIN_VGA_VSYNC &&
               PIN_VGA_HSYNC != PIN_VGA_RED &&
               PIN_VGA_VSYNC != PIN_VGA_RED,
               "VGA synchronization pins conflict with a VGA RGB output");
_Static_assert(PIN_STATUS_LED != PIN_D0 && PIN_STATUS_LED != PIN_D1 &&
               PIN_STATUS_LED != PIN_D2 && PIN_STATUS_LED != PIN_D3 &&
               PIN_STATUS_LED != PIN_D4 && PIN_STATUS_LED != PIN_D5 &&
               PIN_STATUS_LED != PIN_D6 && PIN_STATUS_LED != PIN_D7 &&
               PIN_STATUS_LED != PIN_A0 && PIN_STATUS_LED != PIN_A1 &&
               PIN_STATUS_LED != PIN_A2 &&
               PIN_STATUS_LED != PIN_MEM_R && PIN_STATUS_LED != PIN_CS &&
               PIN_STATUS_LED != PIN_MEM_W && PIN_STATUS_LED != PIN_RESET &&
               PIN_STATUS_LED != PIN_VGA_HSYNC && PIN_STATUS_LED != PIN_VGA_VSYNC &&
               PIN_STATUS_LED != PIN_VGA_RED && PIN_STATUS_LED != PIN_VGA_GREEN &&
               PIN_STATUS_LED != PIN_VGA_BLUE,
               "Status LED pin conflicts with another hardware signal");
_Static_assert(PIN_D0 >= 0 && PIN_D7 <= 28 &&
               PIN_A0 >= 0 && PIN_A2 <= 28 &&
               PIN_VGA_RED >= 0 && PIN_VGA_BLUE <= 28 &&
               PIN_STATUS_LED >= 0 && PIN_STATUS_LED <= 29 &&
               PIN_RESET >= 0 && PIN_RESET <= 29,
               "GPIO pin is outside the RP2040 GPIO range");
_Static_assert(SM_VGA_HSYNC != SM_VGA_RGB &&
               SM_VGA_HSYNC != SM_BUS_READ &&
               SM_VGA_RGB != SM_BUS_READ,
               "PIO0 VGA state machines conflict with bus_read");
_Static_assert(SM_VGA_VSYNC != SM_BUS_WRITE,
               "PIO1 VGA state machines conflict with bus_write");

#endif
