#ifndef PICOVGA_GRAPHICS_VGA_PIXELS_H
#define PICOVGA_GRAPHICS_VGA_PIXELS_H

#include <stdint.h>

void vga_expand_scanline(const uint32_t *source, uint32_t *destination);

#endif
