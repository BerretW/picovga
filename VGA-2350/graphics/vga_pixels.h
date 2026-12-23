#ifndef PICOVGA_GRAPHICS_VGA_PIXELS_H
#define PICOVGA_GRAPHICS_VGA_PIXELS_H

#include <stdint.h>

void vga_expand_scanline(const uint32_t *source, uint32_t *destination);
enum { VGA_RAMP_ROWS = 4, VGA_PALETTE_ROWS = VGA_RAMP_ROWS + 16 };
void vga_palette_row(unsigned int row, uint32_t *destination);

#endif
