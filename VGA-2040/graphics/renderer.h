#ifndef PICOVGA_GRAPHICS_RENDERER_H
#define PICOVGA_GRAPHICS_RENDERER_H

#include <stdint.h>

/** Build one complete text-and-sprite VGA scanline. */
void renderer_render_scanline(uint16_t line, uint32_t *buffer);

#endif
