#include "renderer.h"

#include <string.h>

#include "../config/video_config.h"
#include "../core/registers.h"
#include "../core/sprites.h"
#include "../core/video_memory.h"
#include "../font8x8.h"

static uint8_t text_base;
static uint8_t *coverage;
static LayerView view;
#ifndef PICOVGA_RP2040
static bool text80_frame;
#endif

/* Byte lanes of four pixels, leftmost (MSB of the glyph nibble) first. */
static const uint32_t pixel_select[16] = {
    0x00000000u, 0xff000000u, 0x00ff0000u, 0xffff0000u,
    0x0000ff00u, 0xff00ff00u, 0x00ffff00u, 0xffffff00u,
    0x000000ffu, 0xff0000ffu, 0x00ff00ffu, 0xffff00ffu,
    0x0000ffffu, 0xff00ffffu, 0x00ffffffu, 0xffffffffu
};

void renderer_begin_frame(uint16_t colors[PALETTE_COLORS])
{
    text_base = text_palette_snapshot(colors) << 4;
    view = layers_frame();
#ifndef PICOVGA_RP2040
    text80_frame = video_memory_columns() == TEXT80_COLUMNS && view.mode == 0;
#endif
}

LayerView renderer_view(void) { return view; }
uint8_t renderer_backdrop(void) { return text_base; }

static inline void sprite_draw_eight(uint32_t *buffer, uint16_t x,
                                    uint32_t mask, uint32_t pixels, uint8_t base)
{
    uint8_t *indices = (uint8_t *)buffer;
#ifdef PICOVGA_RP2040
    if (!coverage && x <= LOGICAL_WIDTH - 8u) {
        uint8_t *dst = indices + x;
        if (mask & 0x0000000fu) dst[0] = base | (pixels & 15u);
        if (mask & 0x000000f0u) dst[1] = base | ((pixels >> 4) & 15u);
        if (mask & 0x00000f00u) dst[2] = base | ((pixels >> 8) & 15u);
        if (mask & 0x0000f000u) dst[3] = base | ((pixels >> 12) & 15u);
        if (mask & 0x000f0000u) dst[4] = base | ((pixels >> 16) & 15u);
        if (mask & 0x00f00000u) dst[5] = base | ((pixels >> 20) & 15u);
        if (mask & 0x0f000000u) dst[6] = base | ((pixels >> 24) & 15u);
        if (mask & 0xf0000000u) dst[7] = base | (pixels >> 28);
        return;
    }
#endif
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
        unsigned int source = sprite_source_coord(i, sx, config & SPRITE_MIRROR_X);
        unsigned int shift = (source & 7u) * 4u;
        if ((mask[source / 8u] >> shift) & 15u) {
            indices[x + i] = base | ((pixels[source / 8u] >> shift) & 15u);
            if (coverage) coverage[x + i] = 1;
        }
    }
}

static inline void draw_sprite(uint32_t *buffer, unsigned int id,
                               uint16_t sprite_y, uint32_t config)
{
    if (!(config & SPRITE_ENABLED)) return;
    uint16_t x = config & SPRITE_X_MASK;
    uint16_t y = (config >> SPRITE_Y_SHIFT) & 0xFFu;
    uint16_t row = sprite_y - y;
    unsigned int sy = (config & SPRITE_SCALE_Y_MASK) >> SPRITE_SCALE_Y_SHIFT;
    unsigned int height = sy == 1u ? 8u : sy == 2u ? 32u : 16u;
    if (sprite_y < y || row >= height) return;
    row = sprite_source_coord(row, sy, config & SPRITE_MIRROR_Y);

    uint8_t bank = (config & SPRITE_BANK) != 0u;
    const volatile SpriteSpan *spans = sprites_get_row(id, bank, (uint8_t)row);
    uint8_t base = ((config & SPRITE_PALETTE_MASK) >> SPRITE_PALETTE_SHIFT) << 4;
    if (config & (SPRITE_SCALE_X_MASK | SPRITE_MIRROR_X)) {
        sprite_draw_transformed(buffer, x, config, spans, base);
        return;
    }
    for (uint8_t half = 0; half < 2u; half++) {
        sprite_draw_eight(buffer, x + half * 8u, spans[half].mask, spans[half].pixels, base);
    }
}

static void render_sprites(uint16_t vga_line, uint32_t *buffer)
{
    if (vga_line >= VGA_HEIGHT) return;

    uint16_t sprite_y = vga_line >> 1;
    const volatile uint32_t *configs = sprites_get_configs();
    const volatile uint8_t *groups = sprites_get_band(sprite_y);
    for (unsigned int group = 0; group < SPRITE_BAND_GROUPS; ++group) {
        if (coverage && !(view.mask & (group<16 ? 8u : 16u))) continue;
        unsigned int bits = groups[group];
        for (unsigned int id = group * 8u; bits; bits >>= 1, ++id) {
            if (bits & 1u) draw_sprite(buffer, id, sprite_y, configs[id]);
        }
    }
}

static void render_text(uint16_t vga_line, uint32_t *buffer)
{
    if (vga_line >= VGA_HEIGHT) {
        memset(buffer, 0, sizeof(RenderLine));
        return;
    }

    if (vga_line < VGA_ACTIVE_TOP_BORDER ||
        vga_line >= VGA_HEIGHT - VGA_ACTIVE_BOTTOM_BORDER) {
        if (coverage && view.transparent) return;
        if (coverage) memset(coverage,1,LOGICAL_WIDTH);
        memset(buffer, text_base | (registers_get_color() >> 4), sizeof(RenderLine));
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

        if (cursor_visible && x == cursor_x) bits = (uint8_t)~bits;
        if (!coverage) {
            uint32_t fg = (text_base | (attribute & 15u)) * 0x01010101u;
            uint32_t bg = (text_base | (attribute >> 4)) * 0x01010101u;
            uint32_t high = pixel_select[bits >> 4], low = pixel_select[bits & 15u];
            buffer[x * 2u] = bg ^ ((fg ^ bg) & high);
            buffer[x * 2u + 1u] = bg ^ ((fg ^ bg) & low);
            continue;
        }
        if (view.transparent && bits == 0) continue;
        uint8_t *cell = (uint8_t *)buffer + x * 8u;
        for (unsigned int i = 0; i < 8; ++i) {
            bool fg=(bits & (0x80u >> i))!=0;
            if (!fg && view.transparent) continue;
            coverage[x*8u+i]=1;
            cell[i] = text_base | (fg ? attribute & 15u : attribute >> 4);
        }
    }

}

void renderer_render_scanline(uint16_t line, uint32_t *buffer)
{
    render_text(line,buffer);
    render_sprites(line,buffer);
}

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

#ifndef PICOVGA_RP2040
bool renderer_text80(void) { return text80_frame; }

/* Native 640-pixel line, with 8×16 glyphs (vertical doubling only).
 * Standalone text mode intentionally omits bitmap layers and sprites. */
void renderer_render_text80(uint16_t line, uint32_t *buffer)
{
    if (line >= VGA_HEIGHT) {
        memset(buffer, 0, sizeof(RenderLine80));
        return;
    }
    if (line < VGA_ACTIVE_TOP_BORDER || line >= VGA_HEIGHT - VGA_ACTIVE_BOTTOM_BORDER) {
        memset(buffer, text_base | (registers_get_color() >> 4), sizeof(RenderLine80));
        return;
    }
    uint16_t text_line = line - VGA_ACTIVE_TOP_BORDER;
    uint8_t row = text_line >> 4;
    uint8_t glyph_y = (text_line >> 1) & 7u;
    bool cursor_visible = (registers_get_control() & 1u) &&
        row == registers_get_cursor_y() && (registers_get_frame_count() & 0x10u);
    uint8_t cursor_x = registers_get_cursor_x();
    const uint8_t *chars = video_memory_text80_character_row(row);
    const uint8_t *attrs = video_memory_text80_attribute_row(row);
    const GlyphMemory *glyphs = video_memory_glyphs();
    for (unsigned x = 0; x < TEXT80_COLUMNS; ++x) {
        uint8_t ch = chars[x], attr = attrs[x], bits = 0;
        uint8_t selected = glyphs->selection[ch];
        if (selected & 0x80u) bits = glyphs->bitmap[ch][selected & 1u][glyph_y];
        else if (ch >= 0xA0u) bits = font8x8_petscii[ch - 0xA0u][glyph_y];
        else if (ch >= 0x20u && ch <= 0x7Fu) bits = font8x8[ch - 0x20u][glyph_y];
        if (cursor_visible && x == cursor_x) bits = (uint8_t)~bits;
        uint32_t fg = (text_base | (attr & 15u)) * 0x01010101u;
        uint32_t bg = (text_base | (attr >> 4)) * 0x01010101u;
        buffer[x * 2u] = bg ^ ((fg ^ bg) & pixel_select[bits >> 4]);
        buffer[x * 2u + 1u] = bg ^ ((fg ^ bg) & pixel_select[bits & 15u]);
    }
}
#endif
