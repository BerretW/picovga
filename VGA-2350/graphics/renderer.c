#include "renderer.h"

#include <string.h>

#include "../config/video_config.h"
#include "../core/registers.h"
#include "../core/sprites.h"
#include "../core/video_memory.h"
#include "../font8x8.h"

#ifndef PICOVGA_PGA2350
static const uint32_t nibble_fg_mask[16] = {
    0x000u, 0x200u, 0x040u, 0x240u,
    0x008u, 0x208u, 0x048u, 0x248u,
    0x001u, 0x201u, 0x041u, 0x241u,
    0x009u, 0x209u, 0x049u, 0x249u
};

static const uint32_t nibble_bg_mask[16] = {
    0x249u, 0x049u, 0x209u, 0x009u,
    0x241u, 0x041u, 0x201u, 0x001u,
    0x248u, 0x048u, 0x208u, 0x008u,
    0x240u, 0x040u, 0x200u, 0x000u
};

static inline void sprite_draw_eight(uint32_t *buffer, uint16_t x,
                                    uint32_t mask, uint32_t pixels)
{
    if (x >= LOGICAL_WIDTH) return;
    uint32_t shift = (x & 0x07u) * 3u;
    uint32_t *word = &buffer[x >> 3];
    uint32_t first_mask = (mask << shift) & 0xFFFFFFu;
    *word = (*word & ~first_mask) | ((pixels << shift) & first_mask);
    if (shift != 0u && x + 8u < LOGICAL_WIDTH) {
        uint32_t second_mask = mask >> (24u - shift);
        word[1] = (word[1] & ~second_mask) |
                  ((pixels >> (24u - shift)) & second_mask);
    }
}
#else
static uint8_t text_base;
static uint8_t *coverage;
static LayerView view;

void renderer_begin_frame(uint16_t colors[PALETTE_COLORS])
{
    text_base = text_palette_snapshot(colors) << 4;
    view = layers_frame();
}

LayerView renderer_view(void) { return view; }
uint8_t renderer_backdrop(void) { return text_base; }

static inline void sprite_draw_eight(uint32_t *buffer, uint16_t x,
                                    uint32_t mask, uint32_t pixels, uint8_t base)
{
    uint8_t *indices = (uint8_t *)buffer;
    for (unsigned int i = 0; mask && i < 8 && x + i < LOGICAL_WIDTH; ++i) {
        if (mask & 15u) {
            indices[x + i] = base | (pixels & 15u);
            if (coverage) coverage[x+i]=1;
        }
        mask >>= 4;
        pixels >>= 4;
    }
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void sprite_draw_transformed(uint32_t *buffer, uint16_t x, uint32_t config,
                                    const volatile SpriteSpan *spans, uint8_t base)
{
    unsigned int sx = (config & SPRITE_SCALE_X_MASK) >> SPRITE_SCALE_X_SHIFT;
    unsigned int width = sx == 1u ? 8u : sx == 2u ? 32u : 16u;
    uint32_t mask[2] = {spans[0].mask, spans[1].mask};
    uint32_t pixels[2] = {spans[0].pixels, spans[1].pixels};
    uint8_t *indices = (uint8_t *)buffer;
    for (unsigned int i = 0; i < width && x + i < LOGICAL_WIDTH; ++i) {
        unsigned int source = sx == 1u ? i * 2u : sx == 2u ? i / 2u : i;
        if (config & SPRITE_MIRROR_X) source = 15u - source;
        unsigned int shift = (source & 7u) * 4u;
        if ((mask[source / 8u] >> shift) & 15u) {
            indices[x + i] = base | ((pixels[source / 8u] >> shift) & 15u);
            if (coverage) coverage[x + i] = 1;
        }
    }
}
#endif

static inline void draw_sprite(uint32_t *buffer, unsigned int id,
                               uint16_t sprite_y, uint32_t config)
{
    if (!(config & SPRITE_ENABLED)) return;
    uint16_t x = config & SPRITE_X_MASK;
    uint16_t y = (config >> SPRITE_Y_SHIFT) & 0xFFu;
    uint16_t row = sprite_y - y;
#ifdef PICOVGA_PGA2350
    unsigned int sy = (config & SPRITE_SCALE_Y_MASK) >> SPRITE_SCALE_Y_SHIFT;
    unsigned int height = sy == 1u ? 8u : sy == 2u ? 32u : 16u;
    if (sprite_y < y || row >= height) return;
    if (sy == 1u) row *= 2u;
    else if (sy == 2u) row /= 2u;
    if (config & SPRITE_MIRROR_Y) row = 15u - row;
#else
    if (sprite_y < y || row >= SPRITE_SIZE) return;
#endif

    uint8_t bank = (config & SPRITE_BANK) != 0u;
    const volatile SpriteSpan *spans = sprites_get_row(id, bank, (uint8_t)row);
#ifdef PICOVGA_PGA2350
    uint8_t base = ((config & SPRITE_PALETTE_MASK) >> SPRITE_PALETTE_SHIFT) << 4;
    if (config & (SPRITE_SCALE_X_MASK | SPRITE_MIRROR_X)) {
        sprite_draw_transformed(buffer, x, config, spans, base);
        return;
    }
#endif
    for (uint8_t half = 0; half < 2u; half++) {
#ifdef PICOVGA_PGA2350
        sprite_draw_eight(buffer, x + half * 8u, spans[half].mask, spans[half].pixels, base);
#else
        sprite_draw_eight(buffer, x + half * 8u, spans[half].mask, spans[half].pixels);
#endif
    }
}

static void render_sprites(uint16_t vga_line, uint32_t *buffer)
{
    if (vga_line >= VGA_HEIGHT) return;

    uint16_t sprite_y = vga_line >> 1;
    const volatile uint32_t *configs = sprites_get_configs();
#ifdef PICOVGA_PGA2350
    const volatile uint8_t *groups = sprites_get_band(sprite_y);
    for (unsigned int group = 0; group < SPRITE_COUNT / 8; ++group) {
        if (coverage && !(view.mask & (group<16 ? 8u : 16u))) continue;
        unsigned int bits = groups[group];
        for (unsigned int id = group * 8; bits; bits >>= 1, ++id) {
            if (bits & 1u) draw_sprite(buffer, id, sprite_y, configs[id]);
        }
    }
#else
    for (unsigned int id = 0; id < SPRITE_COUNT; id++) {
        draw_sprite(buffer, id, sprite_y, configs[id]);
    }
#endif
}

static void render_text(uint16_t vga_line, uint32_t *buffer)
{
    if (vga_line >= VGA_HEIGHT) {
        memset(buffer, 0, sizeof(RenderLine));
        return;
    }

    if (vga_line < VGA_ACTIVE_TOP_BORDER ||
        vga_line >= VGA_HEIGHT - VGA_ACTIVE_BOTTOM_BORDER) {
        #ifdef PICOVGA_PGA2350
        if (coverage && view.transparent) return;
        if (coverage) memset(coverage,1,LOGICAL_WIDTH);
        memset(buffer, text_base | (registers_get_color() >> 4), sizeof(RenderLine));
        #else
        uint32_t background =
            (registers_get_color() >> 4) & 0x07u;
        uint32_t background_half = 0x249u * background;
        uint32_t background_word =
            background_half | (background_half << 12);
        for (uint8_t i = 0; i < TEXT_COLUMNS; i++) {
            buffer[i] = background_word;
        }
        #endif
        return;
    }

    uint16_t text_line = vga_line - VGA_ACTIVE_TOP_BORDER;
    uint8_t row = (uint8_t)(text_line >> 4);
    uint8_t glyph_y = (text_line >> 1) & 0x07u;

    uint32_t frame_count = registers_get_frame_count();
    bool cursor_visible =
        (registers_get_control() & 0x01u) &&
        (row == registers_get_cursor_y()) &&
        ((frame_count & 0x10u) != 0u);
    uint8_t cursor_x = registers_get_cursor_x();
    uint8_t *character_row = video_memory_character_row(row);
    uint8_t *attribute_row = video_memory_attribute_row(row);
    const GlyphMemory *glyphs = video_memory_glyphs();

    for (uint8_t x = 0; x < TEXT_COLUMNS; x++) {
        uint8_t character = character_row[x];
        uint8_t attribute = attribute_row[x];
        uint8_t bits;

        uint8_t selection = glyphs->selection[character];
        if (selection & 0x80u) {
            bits = glyphs->bitmap[character][selection & 1u][glyph_y];
        } else if (character >= 0xA0u) {
            bits = font8x8_petscii[character - 0xA0u][glyph_y];
        } else if (character >= 0x20u && character <= 0x7Fu) {
            bits = font8x8[character - 0x20u][glyph_y];
        } else {
            bits = 0x00u;
        }

#ifdef PICOVGA_PGA2350
        if (cursor_visible && x == cursor_x) bits = (uint8_t)~bits;
        if (coverage && view.transparent && bits == 0) continue;
        uint8_t *cell = (uint8_t *)buffer + x * 8u;
        for (unsigned int i = 0; i < 8; ++i) {
            bool fg=(bits & (0x80u >> i))!=0;
            if (coverage) {
                if (!fg && view.transparent) continue;
                coverage[x*8u+i]=1;
            }
            cell[i] = text_base | (fg ? attribute & 15u : attribute >> 4);
        }
#else
        if (((attribute & 0x08u) != 0u) ^
            (cursor_visible && x == cursor_x)) {
            bits = (uint8_t)~bits;
        }

        uint32_t foreground = attribute & 0x07u;
        uint32_t background = (attribute >> 4) & 0x07u;
        uint8_t high_nibble = bits >> 4;
        uint8_t low_nibble = bits & 0x0Fu;
        uint32_t high =
            nibble_fg_mask[high_nibble] * foreground +
            nibble_bg_mask[high_nibble] * background;
        uint32_t low =
            nibble_fg_mask[low_nibble] * foreground +
            nibble_bg_mask[low_nibble] * background;
        buffer[x] = high | (low << 12);
#endif
    }

}

void renderer_render_scanline(uint16_t line, uint32_t *buffer)
{
    render_text(line,buffer);
    render_sprites(line,buffer);
}

#ifdef PICOVGA_PGA2350
void renderer_layers(uint16_t line,uint32_t *buffer,uint8_t *mask)
{
    memset(mask,0,LOGICAL_WIDTH);
    coverage=mask;
    for (unsigned i=0;i<2;i++)
        if (view.mask&(2u<<i)) layers_draw_bg(i,line/2,&view,(uint8_t *)buffer,mask);
    if (view.mask&24) render_sprites(line,buffer);
    if (view.mask&32) render_text(line,buffer);
    coverage=NULL;
}
#endif
