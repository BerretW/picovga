#ifndef PICOVGA_GRAPHICS_RENDERER_H
#define PICOVGA_GRAPHICS_RENDERER_H

#include <stdint.h>
#include "../config/video_config.h"

#ifdef PICOVGA_PGA2350
#include "../core/text_palette.h"
#include "../core/layers.h"
void renderer_begin_frame(uint16_t colors[PALETTE_COLORS]);
LayerView renderer_view(void);
uint8_t renderer_backdrop(void);
void renderer_layers(uint16_t line,uint32_t *buffer,uint8_t *mask);
typedef uint32_t RenderLine[LOGICAL_WIDTH / 4];
#else
typedef uint32_t RenderLine[LINE_BUFFER_WORDS];
#endif

/** Build one complete text-and-sprite VGA scanline. */
void renderer_render_scanline(uint16_t line, uint32_t *buffer);

#endif
