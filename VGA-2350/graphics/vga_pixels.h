#ifndef PICOVGA_GRAPHICS_VGA_PIXELS_H
#define PICOVGA_GRAPHICS_VGA_PIXELS_H

#include <stdint.h>

// The lowest GPIO in each group drives the highest DAC weight.
static inline unsigned int vga_dac_channel(unsigned int level)
{
    return ((level & 1u) << 2) | (level & 2u) | (level >> 2);
}

static inline uint16_t vga_dac_color(unsigned int r, unsigned int g, unsigned int b)
{
    return (uint16_t)(vga_dac_channel(r) | (vga_dac_channel(g) << 3) | (vga_dac_channel(b) << 6));
}

void vga_expand_scanline(const uint32_t *source, uint32_t *destination);
#ifdef PICOVGA_PGA2350
void vga_pack_indices(const uint8_t *indices, const uint16_t *colors, uint32_t *destination);
#endif
enum { VGA_RAMP_ROWS = 4, VGA_PALETTE_ROWS = VGA_RAMP_ROWS + 16 };
void vga_palette_row(unsigned int row, uint32_t *destination);

#endif
