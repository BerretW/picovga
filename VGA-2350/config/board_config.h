#ifndef PICOVGA_CONFIG_BOARD_CONFIG_H
#define PICOVGA_CONFIG_BOARD_CONFIG_H

#if defined(PICOVGA_RP2040)
/* The Waveshare header also defines its clocks and PIO assignment. */
#include "../boards/waveshare_rp2040_zero.h"
#else
#if defined(PICOVGA_PGA2350)
#include "../boards/pimoroni_pga2350.h"
#else
#include "../boards/olimex_rp2350_xxl.h"
#endif

#ifdef PICOVGA_AV_TEST
#define SYSTEM_CLOCK_KHZ 126000u
#else
#define SYSTEM_CLOCK_KHZ 252000u
#endif
#define VGA_PIXEL_CLOCK_HZ 25200000u
#define PIO_VGA_BLOCK pio1
#define PIO_VSYNC_BLOCK pio2
#define PIO_BUS_WRITE_BLOCK pio0
#define PIO_BUS_READ_BLOCK pio0
#define SM_BUS_WRITE 0
#define SM_BUS_READ 1
#define SM_VGA_HSYNC 0
#define SM_VGA_RGB 1
#define SM_VGA_VSYNC 0
#endif

#endif
