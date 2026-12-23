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

static uint8_t test_color;

uint8_t registers_get_color(void) { return test_color; }
uint8_t registers_get_control(void) { return 0u; }
uint8_t registers_get_cursor_x(void) { return 0u; }
uint8_t registers_get_cursor_y(void) { return 0u; }
uint32_t registers_get_frame_count(void) { return 0u; }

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
    return (uint8_t)((buffer[x / 8u] >> ((x % 8u) * 3u)) & 7u);
}

static void test_color_clipping_and_transparency(void)
{
    const uint8_t row[8] = {0x12, 0x38, 0x09, 0xAF, 0x87, 0x65, 0x43, 0x21};
    uint32_t buffer[LINE_BUFFER_WORDS];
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
                if (value >= 1u && value <= 8u) expected = value - 1u;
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
    uint32_t buffer[LINE_BUFFER_WORDS];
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
    uint32_t buffer[LINE_BUFFER_WORDS];
    uint8_t row[8];
    test_color = 0x50;
    for (unsigned value = 0; value < 256u; value++) {
        memset(row, (int)value, sizeof(row));
        sprites_reset();
        upload_color(0, 7, 0, row);
        renderer_render_scanline(0, buffer);
        for (uint8_t offset = 0; offset < 16; offset++) {
            uint8_t index = (uint8_t)((offset & 1u) ? value & 15u : value >> 4);
            uint8_t expected = index >= 1u && index <= 8u ? index - 1u : 5u;
            assert(pixel(buffer, 7u + offset) == expected);
        }
    }
    test_color = 0;
}

static void test_partial_sprite_upload(void)
{
    uint32_t buffer[LINE_BUFFER_WORDS];
    const uint8_t old_row[8] = {0x88, 0, 0, 0, 0, 0, 0, 0};
    uint8_t packet[135] = {0x1B, 3, 0, 7, 0, 0};
    memset(&packet[6], 0x22, 128);
    packet[134] = 1;
    sprites_reset();
    upload_color(0, 7, 0, old_row);
    send(packet, sizeof(packet) - 1);
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 7) == 7u);
    send(&packet[sizeof(packet) - 1], 1);
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 7) == 1u);
    assert(pixel(buffer, 22) == 1u);
    renderer_render_scanline(30, buffer);
    assert(pixel(buffer, 7) == 1u);
}

static void test_sixteen_sprites_and_invalid_packet(void)
{
    uint32_t buffer[LINE_BUFFER_WORDS];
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
            assert(pixel(buffer, id * 18u + offset) == 7u);
        }
    }
}

static void test_glyph_upload_and_restore(void)
{
    uint32_t buffer[LINE_BUFFER_WORDS];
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
    uint32_t buffer[LINE_BUFFER_WORDS];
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

#ifdef PICOVGA_256_SPRITES
static void test_band_membership(void)
{
    uint32_t buffer[LINE_BUFFER_WORDS];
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
#ifdef PICOVGA_256_SPRITES
    test_band_membership();
#endif
    puts("Graphics tests passed");
    return 0;
}
