#include "renderer.h"

#include <string.h>

#include "../config/video_config.h"
#include "../core/registers.h"
#include "../core/sprites.h"
#include "../core/video_memory.h"
#include "../font8x8.h"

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

static inline void sprite_draw_pixel(uint32_t *buffer, uint16_t x,
                                     uint8_t color)
{
    if (x >= LOGICAL_WIDTH) return;
    uint32_t shift = (x & 0x07u) * 3u;
    uint32_t *word = &buffer[x >> 3];
    *word = (*word & ~(0x07u << shift)) |
            ((uint32_t)color << shift);
}

static void render_sprites(uint16_t vga_line, uint32_t *buffer)
{
    if (vga_line >= VGA_HEIGHT) return;

    uint16_t sprite_y = vga_line >> 1;
    for (uint8_t id = 0; id < SPRITE_COUNT; id++) {
        uint32_t config = sprites_get_config(id);
        if ((config & SPRITE_ENABLED) == 0u) continue;

        uint16_t x = config & SPRITE_X_MASK;
        uint16_t y = (config >> SPRITE_Y_SHIFT) & 0xFFu;
        uint16_t row = sprite_y - y;
        if (sprite_y < y || row >= SPRITE_SIZE) continue;

        uint8_t bank = (config & SPRITE_BANK) != 0u;
        if (config & SPRITE_MULTICOLOR) {
            for (uint8_t pair = 0; pair < SPRITE_SIZE / 2u; pair++) {
                uint16_t offset =
                    (uint16_t)row * (SPRITE_SIZE / 2u) + pair;
                uint8_t colors = sprites_get_bitmap_byte(id, bank, offset);
                uint8_t left_color = colors >> 4;
                uint8_t right_color = colors & 0x0Fu;
                if (left_color > 0u && left_color <= 8u) {
                    sprite_draw_pixel(buffer, x + pair * 2u,
                                      left_color - 1u);
                }
                if (right_color > 0u && right_color <= 8u) {
                    sprite_draw_pixel(buffer, x + pair * 2u + 1u,
                                      right_color - 1u);
                }
            }
        } else {
            uint8_t color = (config >> SPRITE_COLOR_SHIFT) & 0x07u;
            uint16_t pixels =
                ((uint16_t)sprites_get_bitmap_byte(
                    id, bank, (uint16_t)row * 2u) << 8) |
                sprites_get_bitmap_byte(id, bank,
                                        (uint16_t)row * 2u + 1u);
            for (uint8_t bit = 0; bit < SPRITE_SIZE; bit++) {
                if (pixels & (0x8000u >> bit)) {
                    sprite_draw_pixel(buffer, x + bit, color);
                }
            }
        }
    }
}

void renderer_render_scanline(uint16_t vga_line, uint32_t *buffer)
{
    if (vga_line >= VGA_HEIGHT) {
        memset(buffer, 0, TEXT_COLUMNS * sizeof(*buffer));
        render_sprites(vga_line, buffer);
        return;
    }

    if (vga_line < VGA_ACTIVE_TOP_BORDER ||
        vga_line >= VGA_HEIGHT - VGA_ACTIVE_BOTTOM_BORDER) {
        uint32_t background =
            (registers_get_color() >> 4) & 0x07u;
        uint32_t background_half = 0x249u * background;
        uint32_t background_word =
            background_half | (background_half << 12);
        for (uint8_t i = 0; i < TEXT_COLUMNS; i++) {
            buffer[i] = background_word;
        }
        render_sprites(vga_line, buffer);
        return;
    }

    uint16_t text_line = vga_line - VGA_ACTIVE_TOP_BORDER;
    uint8_t row = text_line >> 4;
    uint8_t glyph_y = (text_line >> 1) & 0x07u;

    uint32_t frame_count = registers_get_frame_count();
    bool cursor_visible =
        (registers_get_control() & 0x01u) &&
        (row == registers_get_cursor_y()) &&
        ((frame_count & 0x10u) != 0u);
    uint8_t cursor_x = registers_get_cursor_x();
    uint8_t *character_row = video_memory_character_row(row);
    uint8_t *attribute_row = video_memory_attribute_row(row);

    for (uint8_t x = 0; x < TEXT_COLUMNS; x++) {
        uint8_t character = character_row[x];
        uint8_t attribute = attribute_row[x];
        uint8_t bits;

        if (character >= 0xA0u) {
            bits = font8x8_petscii[character - 0xA0u][glyph_y];
        } else if (character >= 0x20u && character <= 0x7Fu) {
            bits = font8x8[character - 0x20u][glyph_y];
        } else {
            bits = 0x00u;
        }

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
    }

    render_sprites(vga_line, buffer);
}
