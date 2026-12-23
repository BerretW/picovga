#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../config/video_config.h"
#include "../core/registers.h"
#include "../core/sprites.h"
#include "../core/video_memory.h"
#include "../graphics/renderer.h"
#include "../core/text_palette.h"
#include "../graphics/vga_pixels.h"

static uint8_t test_color;
static bool test_cursor;

uint8_t registers_get_color(void) { return test_color; }
uint8_t registers_get_control(void) { return test_cursor; }
uint8_t registers_get_cursor_x(void) { return 0u; }
uint8_t registers_get_cursor_y(void) { return 0u; }
uint32_t registers_get_frame_count(void) { return test_cursor ? 16u : 0u; }

static void send(const uint8_t *bytes, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        assert(graphics_receive_byte(bytes[i]));
    }
}

static void upload_color(uint8_t id, uint16_t x, uint8_t y,
                         const uint8_t *row)
{
    uint8_t packet[135] = {0x1B, 3, id, (uint8_t)x,
                           (uint8_t)(x >> 8), y};
    memcpy(&packet[6], row, 8);
    packet[134] = 1;
    send(packet, sizeof(packet));
}

static void upload_mono(uint8_t id, uint16_t x, uint8_t y,
                        uint16_t bits, uint8_t color)
{
    uint8_t packet[40] = {0x1B, 1, id, (uint8_t)x,
                          (uint8_t)(x >> 8), y, color};
    packet[7] = (uint8_t)(bits >> 8);
    packet[8] = (uint8_t)bits;
    packet[39] = 1;
    send(packet, sizeof(packet));
}

static uint8_t pixel(const uint32_t *buffer, uint16_t x)
{
#ifdef PICOVGA_PGA2350
    return ((const uint8_t *)buffer)[x] & 15u;
#else
    return (uint8_t)((buffer[x / 8u] >> ((x % 8u) * 3u)) & 7u);
#endif
}

static uint8_t color_index(uint8_t nibble, uint8_t background)
{
#ifdef PICOVGA_PGA2350
    return nibble ? nibble : background;
#else
    return nibble >= 1 && nibble <= 8 ? nibble - 1 : background;
#endif
}

static void test_color_clipping_and_transparency(void)
{
    const uint8_t row[8] = {0x12, 0x38, 0x09, 0xAF, 0x87, 0x65, 0x43, 0x21};
    RenderLine buffer;
    test_color = 0x50;
    for (uint16_t x = 0; x < LOGICAL_WIDTH; x++) {
        sprites_reset();
        upload_color(15, x, 0, row);
        renderer_render_scanline(0, buffer);
        for (uint16_t px = 0; px < LOGICAL_WIDTH; px++) {
            uint8_t expected = 5u;
            if (px >= x && px - x < 16u) {
                uint16_t offset = px - x;
                uint8_t value = row[offset / 2u];
                value = (offset & 1u) ? value & 15u : value >> 4;
                expected = color_index(value, expected);
            }
            if (pixel(buffer, px) != expected) {
                fprintf(stderr, "color x=%u pixel=%u got=%u expected=%u word=%06x bg=%u\n",
                        x, px, pixel(buffer, px), expected, buffer[0], test_color);
                assert(false);
            }
        }
    }
    test_color = 0;
}

static void test_mono_clipping_and_priority(void)
{
    RenderLine buffer;
    for (uint16_t x = 0; x < LOGICAL_WIDTH; x++) {
        sprites_reset();
        upload_mono(0, x, 0, 0xA55Au, 3);
        renderer_render_scanline(0, buffer);
        for (uint16_t px = 0; px < LOGICAL_WIDTH; px++) {
            uint8_t expected = 0u;
            if (px >= x && px - x < 16u &&
                (0x8000u >> (px - x) & 0xA55Au)) {
                expected = 3u;
            }
            assert(pixel(buffer, px) == expected);
        }
    }

    sprites_reset();
    upload_mono(0, 7, 0, 0xFFFFu, 3);
    upload_mono(15, 7, 0, 0x8000u, 6);
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 7) == 6u);
    assert(pixel(buffer, 8) == 3u);
    const uint8_t move[] = {0x1B, 2, 15, 8, 0, 0, 1};
    send(move, sizeof(move));
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 7) == 3u);
    assert(pixel(buffer, 8) == 6u);
}

static void test_all_color_pairs(void)
{
    RenderLine buffer;
    uint8_t row[8];
    test_color = 0x50;
    for (unsigned value = 0; value < 256u; value++) {
        memset(row, (int)value, sizeof(row));
        sprites_reset();
        upload_color(0, 7, 0, row);
        renderer_render_scanline(0, buffer);
        for (uint8_t offset = 0; offset < 16; offset++) {
            uint8_t index = (uint8_t)((offset & 1u) ? value & 15u : value >> 4);
            uint8_t expected = color_index(index, 5);
            assert(pixel(buffer, 7u + offset) == expected);
        }
    }
    test_color = 0;
}

static void test_partial_sprite_upload(void)
{
    RenderLine buffer;
    const uint8_t old_row[8] = {0x88, 0, 0, 0, 0, 0, 0, 0};
    uint8_t packet[135] = {0x1B, 3, 0, 7, 0, 0};
    memset(&packet[6], 0x22, 128);
    packet[134] = 1;
    sprites_reset();
    upload_color(0, 7, 0, old_row);
    send(packet, sizeof(packet) - 1);
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 7) == color_index(8, 0));
    send(&packet[sizeof(packet) - 1], 1);
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 7) == color_index(2, 0));
    assert(pixel(buffer, 22) == color_index(2, 0));
    renderer_render_scanline(30, buffer);
    assert(pixel(buffer, 7) == color_index(2, 0));
}

static void test_sixteen_sprites_and_invalid_packet(void)
{
    RenderLine buffer;
    sprites_reset();
    for (unsigned int id = 0; id < 16; id++) {
        upload_mono(id, id * 18u, 0, 0x8000u, (id % 7u) + 1u);
    }
    renderer_render_scanline(0, buffer);
    for (unsigned int id = 0; id < 16; id++) {
        assert(pixel(buffer, id * 18u) == (id % 7u) + 1u);
    }
    const uint8_t invalid[] = {0x1B, 2, 15, 0, 2, 0, 0};
    send(invalid, sizeof(invalid));
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 15u * 18u) == 2u);

    uint8_t row[8];
    memset(row, 0x88, sizeof(row));
    sprites_reset();
    for (unsigned int id = 0; id < 16; id++) {
        upload_color(id, id * 18u, 0, row);
    }
    renderer_render_scanline(0, buffer);
    for (unsigned int id = 0; id < 16; id++) {
        for (uint8_t offset = 0; offset < 16; offset++) {
            assert(pixel(buffer, id * 18u + offset) == color_index(8, 0));
        }
    }
}

static void test_glyph_upload_and_restore(void)
{
    RenderLine buffer;
    const uint8_t define[] = {0x1B, 4, 'A', 0x80, 0x40, 0x20, 0x10,
                              0x08, 0x04, 0x02, 0x01};
    const uint8_t restore[] = {0x1B, 5, 'A'};
    sprites_reset();
    video_memory_reset_glyphs();
    video_memory_clear(7);
    video_memory_set_character(0, 'A');
    renderer_render_scanline(VGA_ACTIVE_TOP_BORDER, buffer);
    uint32_t original = buffer[0];
    send(define, sizeof(define) - 1);
    renderer_render_scanline(VGA_ACTIVE_TOP_BORDER, buffer);
    assert(buffer[0] == original);
    send(&define[sizeof(define) - 1], 1);
    for (uint8_t row = 0; row < 8; row++) {
        renderer_render_scanline(VGA_ACTIVE_TOP_BORDER + row * 2u, buffer);
        for (uint8_t x = 0; x < 8; x++) {
            assert(pixel(buffer, x) == (x == row ? 7u : 0u));
        }
    }
    send(restore, sizeof(restore));
    renderer_render_scanline(VGA_ACTIVE_TOP_BORDER, buffer);
    assert(buffer[0] == original);
    send(define, sizeof(define));
    video_memory_reset_glyphs();
    renderer_render_scanline(VGA_ACTIVE_TOP_BORDER, buffer);
    assert(buffer[0] == original);
}

static void test_full_sprite_id_range(void)
{
    RenderLine buffer;
    sprites_reset();
    for (unsigned int id = 0; id < 256; ++id) {
        upload_mono(id, id, 0, 0x8000u, 1u + id % 7u);
    }
    renderer_render_scanline(0, buffer);
    for (unsigned int id = 0; id < 256; ++id) {
        assert(pixel(buffer, id) == (id < SPRITE_COUNT ? 1u + id % 7u : 0u));
    }
    const uint8_t move[] = {0x1B, 2, 255, 0, 0, 0, 1};
    send(move, sizeof(move));
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 0) == (SPRITE_COUNT == 256 ? 4u : 1u));
    assert(pixel(buffer, 255) == 0u);
}

#ifdef PICOVGA_PGA2350
static void test_band_membership(void)
{
    RenderLine buffer;
    uint8_t move[] = {0x1B, 2, 255, 0, 0, 239, 1};
    uint8_t packet[40] = {0x1B, 1, 255, 0, 0, 15, 3};
    memset(packet + 7, 255, 32);
    packet[39] = 1;
    sprites_reset();
    send(packet, sizeof(packet));
    renderer_render_scanline(32, buffer);
    assert(pixel(buffer, 0) == 3);
    send(move, sizeof(move));
    renderer_render_scanline(32, buffer);
    assert(pixel(buffer, 0) == 0);
    renderer_render_scanline(478, buffer);
    assert(pixel(buffer, 0) == 3);
    move[6] = 0;
    send(move, sizeof(move));
    renderer_render_scanline(478, buffer);
    assert(pixel(buffer, 0) == 0);
}
#endif

#ifdef PICOVGA_PGA2350
static void test_text_palette(void)
{
    uint16_t frame[PALETTE_COLORS] = {0};
    RenderLine line;
    uint32_t dma[VGA_LINE_WORDS];
    const uint8_t define[] = {27, 4, 1, 128,128,128,128,128,128,128,128};
    const uint8_t entry[] = {27, 6, 15, 14, 0x23, 1};
    text_palette_init();
    sprites_reset();
    send(define, sizeof(define));
    video_memory_clear(0xfe);
    video_memory_set_character(0, 1);
    video_memory_set_character(999, 1);
    for (unsigned int i = 0; i < 256; ++i) {
        video_memory_set_attribute(0, (uint8_t)i);
        renderer_render_scanline(VGA_ACTIVE_TOP_BORDER, line);
        assert(pixel(line, 0) == (i & 15) && pixel(line, 1) == (i >> 4));
    }
    video_memory_set_attribute(0, 0xfe);
    test_cursor = true;
    renderer_render_scanline(VGA_ACTIVE_TOP_BORDER, line);
    assert(pixel(line, 0) == 15 && pixel(line, 1) == 14);
    test_cursor = false;
    text_palette_snapshot(frame);
    uint16_t old = frame[14];
    send(entry, sizeof(entry)-1);
    text_palette_select(15);
    renderer_begin_frame(frame);
    assert(frame[14] == old);
    send(entry+5, 1);
    assert(frame[14] == old);
    renderer_render_scanline(VGA_ACTIVE_TOP_BORDER, line);
    assert(pixel(line, 0) == 14 && pixel(line, 1) == 15);
    vga_pack_indices((uint8_t *)line, frame, dma);
    assert((dma[0] & 511u) == old);
    renderer_begin_frame(frame);
    assert(frame[254] == (4u | (2u << 3) | (6u << 6)) && frame[255] == 511);
    renderer_render_scanline(VGA_HEIGHT - VGA_ACTIVE_BOTTOM_BORDER - 1, line);
    vga_pack_indices((uint8_t *)line, frame, dma);
    assert((dma[312/3] & 511u) == frame[254] && dma[VGA_LINE_WORDS-1] == (511u | (511u<<9)));
    upload_mono(0, 0, 20, 0x8000, 6);
    renderer_render_scanline(VGA_ACTIVE_TOP_BORDER, line);
    assert(((uint8_t *)line)[0] == 6 && ((uint8_t *)line)[1] == 255);
    text_palette_define(15, 14, 0x88, 1);
    text_palette_select(16);
    assert(text_palette_snapshot(frame) == 15);
    assert(frame[254] == vga_dac_color(1,2,3));
    text_palette_select(0);
    text_palette_snapshot(frame);
    assert(frame[14] == old);
    assert(text_attribute(0xfe, true) == 0xef);
    for (unsigned int rgb = 0; rgb < 512; ++rgb) {
        unsigned int r = rgb >> 6, g = (rgb >> 3) & 7, b = rgb & 7;
        static const uint16_t wire[] = {0,4,2,6,1,5,3,7};
        text_palette_define(0, 0, (uint8_t)(g*16+b), (uint8_t)r);
        text_palette_snapshot(frame);
        assert(frame[0] == (wire[r] | (wire[g]<<3) | (wire[b]<<6)));
    }
    text_palette_reset();
    text_palette_snapshot(frame);
    assert(frame[0] == 0 && frame[14] == old);
}

static void test_sprite_palettes(void)
{
    uint16_t colors[PALETTE_COLORS];
    RenderLine line;
    uint32_t dma[VGA_LINE_WORDS];
    const uint8_t row[] = {0xf0,0,0,0,0,0,0,0};
    uint8_t select[] = {27,7,255,15};
    sprites_reset();
    send(select,sizeof(select));
    upload_color(255,0,0,row);
    upload_mono(1,0,0,0xe000,15);
    select[2] = 1; select[3] = 4;
    send(select,sizeof(select));
    sprites_move(1,0,0,true);
    text_palette_define(15,15,0x12,3);
    text_palette_define(4,15,0x34,5);
    text_palette_select(2);
    renderer_begin_frame(colors);
    renderer_render_scanline(0,line);
    text_palette_define(4,15,0x00,0);
    vga_pack_indices((uint8_t *)line,colors,dma);
    uint32_t a = vga_dac_color(3,1,2), b = vga_dac_color(5,3,4);
    assert(dma[0] == (a | (b << 9) | (b << 18)));
    renderer_begin_frame(colors);
    vga_pack_indices((uint8_t *)line,colors,dma);
    assert(dma[0] == a);
    select[3] = 16;
    send(select,sizeof(select));
    renderer_render_scanline(0,line);
    assert(((uint8_t *)line)[1] == 0x4f);
}
#endif

int main(void)
{
    video_memory_clear(0);
    test_color_clipping_and_transparency();
    test_mono_clipping_and_priority();
    test_all_color_pairs();
    test_partial_sprite_upload();
    test_sixteen_sprites_and_invalid_packet();
    test_glyph_upload_and_restore();
    test_full_sprite_id_range();
#ifdef PICOVGA_PGA2350
    test_text_palette();
    test_sprite_palettes();
#endif
#ifdef PICOVGA_PGA2350
    test_band_membership();
#endif
    puts("Graphics tests passed");
    return 0;
}
