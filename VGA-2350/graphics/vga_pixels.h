#ifndef PICOVGA_GRAPHICS_VGA_PIXELS_H
#define PICOVGA_GRAPHICS_VGA_PIXELS_H

#include <stdint.h>

#ifndef PICOVGA_RP2040
#include "../config/board_config.h"
#endif

#ifdef PICOVGA_RP2040
/* RGB111 on three consecutive pins: red bit 0, green bit 1, blue bit 2. */
static inline uint16_t vga_dac_color(unsigned int r, unsigned int g, unsigned int b)
{
    return (uint16_t)((r >> 2) | ((g >> 2) << 1) | ((b >> 2) << 2));
}

/* DAC value back to 0x0RGB with one hex digit (0..7) per channel. */
static inline unsigned int vga_dac_rgb333(unsigned int color)
{
    return ((color & 1u) ? 0x700u : 0u) | ((color & 2u) ? 0x070u : 0u) |
           ((color & 4u) ? 0x007u : 0u);
}

/* 320 palette indices to 40 words of eight 3-bit pixels. */
void vga_pack_indices(const uint8_t *indices, const uint16_t *colors, uint32_t *destination);
#else
static inline unsigned int vga_dac_channel(unsigned int level)
{
#ifdef VGA_DAC_REVERSE_CHANNEL_BITS
    return ((level & 1u) << 2) | (level & 2u) | (level >> 2);
#else
    return level;
#endif
}

static inline uint16_t vga_dac_color(unsigned int r, unsigned int g, unsigned int b)
{
    return (uint16_t)(vga_dac_channel(r) | (vga_dac_channel(g) << 3) | (vga_dac_channel(b) << 6));
}

static inline unsigned int vga_dac_rgb333(unsigned int color)
{
    return (vga_dac_channel(color & 7u) << 8) | (vga_dac_channel((color >> 3) & 7u) << 4) |
           vga_dac_channel((color >> 6) & 7u);
}

void vga_pack_indices(const uint8_t *indices, const uint16_t *colors, uint32_t *destination);
void vga_pack_indices80(const uint8_t *indices, const uint16_t *colors, uint32_t *destination);
enum { VGA_RAMP_ROWS = 4, VGA_PALETTE_ROWS = VGA_RAMP_ROWS + 16 };
void vga_palette_row(unsigned int row, uint32_t *destination);
#endif

#endif
