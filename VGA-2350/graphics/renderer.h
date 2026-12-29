#ifndef PICOVGA_GRAPHICS_RENDERER_H
#define PICOVGA_GRAPHICS_RENDERER_H

#include <stdint.h>
#include <stdbool.h>
#include "../config/video_config.h"
#include "../core/text_palette.h"
#include "../core/layers.h"

/* One line of 8-bit palette indices, four pixels per word. */
typedef uint32_t RenderLine[LOGICAL_WIDTH / 4];

void renderer_begin_frame(uint16_t colors[PALETTE_COLORS]);
LayerView renderer_view(void);
uint8_t renderer_backdrop(void);
#ifndef PICOVGA_RP2040
typedef uint32_t RenderLine80[VGA_WIDTH / 4];
bool renderer_text80(void);
void renderer_render_text80(uint16_t line, uint32_t *buffer);
#endif
void renderer_layers(uint16_t line,uint32_t *buffer,uint8_t *mask);

/** Build one complete text-and-sprite VGA scanline. */
void renderer_render_scanline(uint16_t line, uint32_t *buffer);

#endif
