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

#include "../core/layers.h"
#include "../hardware/audio.h"
#include "../core/storage.h"
static uint8_t device, command, payload[255];
static unsigned length, calls;
static uint8_t written_register, written_value, window;
static void record_device(uint8_t group, uint8_t op, const uint8_t *p, unsigned n)
{
    device=group; command=op; length=n; ++calls;
    memcpy(payload,p,n);
}
void audio_command(uint8_t op,const uint8_t *p,unsigned n) { record_device(9,op,p,n); }
void storage_command(uint8_t op,const uint8_t *p,unsigned n) { record_device(10,op,p,n); }
void registers_refresh_response(void) {}
void registers_write(uint8_t id, uint8_t value) { written_register=id; written_value=value; }
void registers_open_window(uint8_t id) { window=id; }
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

static void test_register_window(void)
{
    const uint8_t write[] = {27, 13, REG_SPR_ID, 27};
    const uint8_t outside[] = {27, 13, REG_CONTROL, 1};
    const uint8_t open[] = {27, 14, REG_API_ID};
    sprites_reset();
    send(write, sizeof(write));
    assert(written_register == REG_SPR_ID && written_value == 27);
    send(outside, sizeof(outside));
    assert(written_register == REG_SPR_ID);
    send(open, sizeof(open));
    assert(window == REG_API_ID && !graphics_receive_byte('A'));
}

static void test_device_dispatch(void)
{
    const uint8_t sector[]={27,10,0x19,4,128,0,27,42};
    const uint8_t audio[]={27,9,3,0};
    sprites_reset();
    send(sector,sizeof(sector)-1); assert(calls==0);
    send(sector+sizeof(sector)-1,1);
    assert(calls==1 && device==10 && command==0x19 && length==4 && payload[2]==27);
    send(audio,sizeof(audio));
    assert(calls==2 && device==9 && command==3 && length==0);
    uint8_t large[259]={27,10,0xff,255};
    memset(large+4,27,255); send(large,sizeof(large));
    assert(calls==3 && length==255 && payload[254]==27 && !graphics_receive_byte('A'));
    send(sector,5); sprites_reset();
    assert(!graphics_receive_byte('A') && calls==3);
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
    return ((const uint8_t *)buffer)[x] & 15u;
}

static uint8_t color_index(uint8_t nibble, uint8_t background)
{
    return nibble ? nibble : background;
}

/* One DAC pixel from a packed DMA line. */
static uint32_t sample(const uint32_t *words,unsigned x)
{
#ifdef PICOVGA_RP2040
    return (words[x/8]>>(3*(x%8)))&7u;
#else
    return (words[x/3]>>(9*(x%3)))&511u;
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
            if (px >= x && px - x < 16) {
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
            if (px >= x && px - x < 16 &&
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

    test_color = 0x50;
    for (unsigned value = 0; value < 256; value++) {
        uint16_t bits = (uint16_t)((value << 8) | (value ^ 255u));
        sprites_reset();
        upload_mono(0, 7, 0, bits, 0);
        renderer_render_scanline(0, buffer);
        for (unsigned x = 0; x < 16; x++)
            assert(pixel(buffer, 7 + x) == ((bits & (0x8000u >> x)) ? 0u : 5u));
    }
    test_color = 0;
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
        assert(pixel(buffer, id) == 1u + id % 7u);
    }
    const uint8_t move[] = {0x1B, 2, 255, 0, 0, 0, 1};
    send(move, sizeof(move));
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 0) == 4u);

    const uint8_t move_band[] = {0x1B, 2, 254, 0, 1, 16, 1};
    send(move_band, sizeof(move_band));
    renderer_render_scanline(0, buffer);
    assert(pixel(buffer, 254) == 0u);
    renderer_render_scanline(32, buffer);
    assert(pixel(buffer, 256) == 3u);
    sprites_reset();
    renderer_render_scanline(32, buffer);
    assert(pixel(buffer, 256) == 0u);
    assert(pixel(buffer, 255) == 0u);
}

static void test_sprite_transform(void)
{
    static const uint8_t sizes[] = {8, 16, 32};
    static const uint16_t xs[] = {0, 7, 311, 319};
    static const uint8_t ys[] = {0, 15, 230, 239};
    uint8_t upload[135] = {27, 3, 255};
    uint8_t transform[] = {27, 11, 255, 16, 16, 0};
    uint8_t palette[] = {27, 7, 255, 4};
    RenderLine line;
    uint16_t colors[PALETTE_COLORS];
    for (unsigned y = 0; y < 16; ++y) {
        for (unsigned x = 0; x < 16; x += 2) {
            unsigned a = (x + 3u * y) % 16u;
            unsigned b = (x + 1u + 3u * y) % 16u;
            upload[6u + y * 8u + x / 2u] = (uint8_t)(a * 16u + b);
        }
    }
    upload[134] = 1;
    text_palette_select(0);
    renderer_begin_frame(colors);
    video_memory_clear(0x50);
    test_color = 0x50;
    for (unsigned wi = 0; wi < 3; ++wi) {
        for (unsigned hi = 0; hi < 3; ++hi) {
            for (unsigned flags = 0; flags < 4; ++flags) {
                for (unsigned pos = 0; pos < 4; ++pos) {
                    unsigned x = xs[pos], y = ys[pos];
                    sprites_reset();
                    transform[3] = sizes[wi];
                    transform[4] = sizes[hi];
                    transform[5] = (uint8_t)flags;
                    send(transform, sizeof(transform));
                    assert(sprites_transform_status() == 0);
                    send(palette, sizeof(palette));
                    upload[3] = (uint8_t)x;
                    upload[4] = (uint8_t)(x >> 8);
                    upload[5] = (uint8_t)y;
                    send(upload, sizeof(upload));
                    unsigned last = y + sizes[hi];
                    if (last >= LOGICAL_HEIGHT) last = LOGICAL_HEIGHT - 1;
                    for (unsigned row = y ? y - 1 : 0; row <= last; ++row) {
                        renderer_render_scanline((uint16_t)(row * 2), line);
                        for (unsigned px = 0; px < LOGICAL_WIDTH; ++px) {
                            uint8_t expected = 0x05;
                            if (row >= y && row < y + sizes[hi] &&
                                px >= x && px < x + sizes[wi]) {
                                unsigned source_x = (px - x) * 16u / sizes[wi];
                                unsigned source_y = (row - y) * 16u / sizes[hi];
                                if (flags & 1u) source_x = 15u - source_x;
                                if (flags & 2u) source_y = 15u - source_y;
                                unsigned color = (source_x + 3u * source_y) % 16u;
                                if (color) expected = (uint8_t)(0x40u | color);
                            }
                            assert(((uint8_t *)line)[px] == expected);
                        }
                    }
                }
            }
        }
    }
    uint32_t previous = sprites_get_config(255);
    transform[3] = 9;
    send(transform, sizeof(transform) - 1);
    assert(sprites_transform_status() == 0 && sprites_get_config(255) == previous);
    send(transform + sizeof(transform) - 1, 1);
    assert(sprites_transform_status() == 1 && sprites_get_config(255) == previous);
    transform[3] = 16;
    transform[4] = 7;
    send(transform, sizeof(transform));
    assert(sprites_transform_status() == 1 && sprites_get_config(255) == previous);
    transform[4] = 16;
    transform[5] = 4;
    send(transform, sizeof(transform));
    assert(sprites_transform_status() == 1 && sprites_get_config(255) == previous);
    transform[5] = 0;
    send(transform, sizeof(transform));
    assert(sprites_transform_status() == 0);

    uint8_t mono[40] = {27, 1, 255, 20, 0, 15, 6};
    mono[37] = 0x80;
    mono[38] = 0x01;
    mono[39] = 1;
    transform[3] = 8;
    transform[4] = 32;
    transform[5] = 3;
    send(transform, sizeof(transform));
    send(mono, sizeof(mono));
    renderer_render_scanline(30, line);
    assert(((uint8_t *)line)[20] == 0x46 && ((uint8_t *)line)[21] == 5);
    renderer_render_scanline(32, line);
    assert(((uint8_t *)line)[20] == 0x46);
    assert(sprites_move(255, 319, 239, true) == SPR_OK);
    renderer_render_scanline(478, line);
    assert(((uint8_t *)line)[319] == 0x46);
    renderer_render_scanline(30, line);
    assert(((uint8_t *)line)[20] == 5);
    sprites_reset();
    assert(sprites_get_config(255) == 0 && sprites_transform_status() == 0);
    test_color = 0;
    video_memory_clear(0);
}

static uint8_t query_sprite_collision(uint8_t first, uint8_t second)
{
    uint8_t packet[] = {27, 12, first, second};
    send(packet, sizeof(packet));
    return sprites_collision_status();
}

static void test_sprite_collision(void)
{
    uint8_t transform_a[] = {27, 11, 0, 32, 8, 3};
    uint8_t transform_b[] = {27, 11, 1, 8, 32, 0};
    uint8_t reset_a[] = {27, 11, 0, 16, 16, 0};
    uint8_t reset_b[] = {27, 11, 1, 16, 16, 0};
    sprites_reset();
    uint8_t mono[40] = {27, 1, 0, 10, 0, 20, 0};
    memset(mono + 7, 255, 32);
    mono[39] = 1;
    send(mono, sizeof(mono));
    uint8_t color[135] = {27, 3, 1, 26, 0, 20};
    memset(color + 6, 0x11, 128);
    color[134] = 1;
    send(color, sizeof(color));
    assert(sprites_move(0, 10, 20, true) == SPR_OK);
    assert(sprites_move(1, 26, 20, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 0);
    assert(query_sprite_collision(0, 0) == 0);

    assert(sprites_move(1, 25, 20, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 1);
    send(transform_a, sizeof(transform_a));
    assert(sprites_transform_status() == 0);
    assert(sprites_move(1, 41, 20, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 1);
    assert(sprites_move(1, 42, 20, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 0);

    assert(sprites_move(1, 41, 27, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 1);
    assert(sprites_move(1, 41, 28, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 0);
    send(transform_b, sizeof(transform_b));
    assert(sprites_transform_status() == 0);
    assert(sprites_move(1, 41, 27, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 1);
    assert(sprites_move(1, 42, 27, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 0);
    assert(sprites_move(1, 41, 27, false) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 0);

    assert(sprites_move(0, 319, 239, true) == SPR_OK);
    assert(sprites_move(1, 319, 239, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 1);
    send(reset_a, sizeof(reset_a));
    send(reset_b, sizeof(reset_b));
    assert(sprites_move(0, 80, 80, true) == SPR_OK);
    assert(sprites_move(1, 96, 80, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 0);

    memset(mono + 7, 0, 32);
    mono[7 + 11 * 2 + 1] = 0x40; /* (9,11), opaque even with mono color 0 */
    send(mono, sizeof(mono));
    send(transform_a, sizeof(transform_a));
    memset(color + 6, 0, 128);
    send(color, sizeof(color));
    assert(sprites_move(1, 22, 22, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 0);
    color[6] = 0x10;
    send(color, sizeof(color));
    assert(sprites_move(1, 22, 22, true) == SPR_OK);
    assert(query_sprite_collision(0, 1) == 1);
    assert(sprites_move(1, 24, 22, true) == SPR_OK);
    assert(query_sprite_collision(1, 0) == 0);
    sprites_reset();
    assert(sprites_collision_status() == 0);
}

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
    assert(sample(dma,0) == old);
    renderer_begin_frame(frame);
    assert(frame[254] == vga_dac_color(1,2,3) && frame[255] == vga_dac_color(7,7,7));
    renderer_render_scanline(VGA_HEIGHT - VGA_ACTIVE_BOTTOM_BORDER - 1, line);
    vga_pack_indices((uint8_t *)line, frame, dma);
    assert(sample(dma,312) == frame[254]);
    assert(sample(dma,318) == frame[255] && sample(dma,319) == frame[255]);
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
        text_palette_define(0, 0, (uint8_t)(g*16+b), (uint8_t)r);
        text_palette_snapshot(frame);
#if defined(PICOVGA_RP2040)
        assert(frame[0] == ((r>>2) | ((g>>2)<<1) | ((b>>2)<<2)));
#elif defined(PICOVGA_PGA2350)
        static const uint16_t wire[] = {0,4,2,6,1,5,3,7};
        assert(frame[0] == (wire[r] | (wire[g]<<3) | (wire[b]<<6)));
#else
        assert(frame[0] == (r | (g<<3) | (b<<6)));
#endif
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
    assert(sample(dma,0) == a && sample(dma,1) == b && sample(dma,2) == b);
    renderer_begin_frame(colors);
    vga_pack_indices((uint8_t *)line,colors,dma);
    assert(sample(dma,0) == a && sample(dma,1) == 0 && sample(dma,2) == 0);
    select[3] = 16;
    send(select,sizeof(select));
    renderer_render_scanline(0,line);
    assert(((uint8_t *)line)[1] == 0x4f);
}

static void gfx(uint8_t op,const uint8_t *payload,unsigned n)
{
    const uint8_t head[]={27,8,op,(uint8_t)n};
    send(head,sizeof(head)); send(payload,n);
}

static void seek(unsigned target,unsigned address)
{
    uint8_t p[]={(uint8_t)target,(uint8_t)address,(uint8_t)(address>>8),(uint8_t)(address>>16)};
    gfx(3,p,sizeof(p));
}

static void test_layers(void)
{
    RenderLine line;
    uint8_t cov[320]={0};
    uint16_t colors[256];
    uint32_t words[215];
    uint8_t setup[]={1,1,1}, point[]={63,1,239,0,0x23,1};
    uint8_t rect[]={0,0,0,0,64,1,240,0,0x77,7};
    layers_init(); sprites_reset(); text_palette_reset();
    gfx(0,setup,3);
    assert(layers_frame().mode==0);
    gfx(2,NULL,0); renderer_begin_frame(colors);
    LayerView v=renderer_view();
    assert(v.mode==1);
    gfx(7,rect,10); assert(layers_response(1)==GFX_BUSY);
    while (layers_response(1)==GFX_BUSY) layers_step();
    gfx(6,point,6);
    unsigned readback = vga_dac_rgb333(vga_dac_color(1,2,3));
    seek(0,153598); gfx(5,NULL,0); assert(layers_response(2)==(readback & 255));
    gfx(5,NULL,0); assert(layers_response(2)==(readback >> 8));
    gfx(5,NULL,0); assert(layers_response(1)==GFX_INVALID);
    layers_pack_lowres(&v,479,(uint8_t*)line,cov,colors,0,words);
    assert(sample(words,318)==vga_dac_color(7,7,7) && sample(words,319)==vga_dac_color(1,2,3));
    seek(0,153596);
    uint8_t bad[]={0,0,0x80,0};
    gfx(4,bad,4); assert(layers_response(1)==GFX_INVALID);
    gfx(5,NULL,0); assert(layers_response(2)==0x77);

#ifdef PICOVGA_RP2040
    setup[0]=2; gfx(0,setup,3); assert(layers_response(1)==GFX_INVALID);
    setup[0]=1;
#else
    // Bottom two physical rows have distinct RGB332 pixels, including x=639.
    setup[0]=2; gfx(0,setup,3); gfx(2,NULL,0); renderer_begin_frame(colors);
    v=renderer_view();
    for (unsigned y=478;y<480;y++) {
        seek(0,y*640);
        for (unsigned x=0;x<640;x+=128) {
            uint8_t block[128];
            for (unsigned i=0;i<128;i++) block[i]=(uint8_t)(x+i+y);
            gfx(4,block,128);
        }
    }
    uint32_t first[215], second[215];
    for (unsigned pattern=0;pattern<4;pattern++) {
        v.mask = pattern & 1;
        for (unsigned x=0;x<320;x++) {
            ((uint8_t *)line)[x] = (uint8_t)(x * 37);
            cov[x] = pattern < 2 ? 0 : (uint8_t)(x % 3 != 0);
        }
        first[214]=second[214]=0xabcdef;
        layers_pack_hires_pair(&v,478,(uint8_t *)line,cov,colors,123,first,second);
        for (unsigned row=0;row<2;row++) {
            for (unsigned x=0;x<640;x++) {
                uint8_t c=(uint8_t)(x+478+row);
                static const unsigned blue[]={0,2,5,7};
                unsigned expected = cov[x/2] ? colors[((uint8_t *)line)[x/2]] :
                    v.mask ? vga_dac_color(c>>5,(c>>2)&7,blue[c&3]) : 123;
                assert(sample(row ? second : first,x)==expected);
            }
        }
        assert(first[214]==0xabcdef && second[214]==0xabcdef);
        assert((first[213]>>9)==0 && (second[213]>>9)==0);
    }
#endif
    // At the origin two map cells, two sprite groups, and the HUD overlap.
    uint8_t cell[]={1,2}, tile[32];
    memset(tile,0xde,sizeof(tile)); seek(3,32); gfx(4,tile,32);
    seek(1,0); gfx(4,cell,2); cell[1]=3; seek(2,0); gfx(4,cell,2);
    upload_mono(127,0,0,0x8000,6); upload_mono(128,0,0,0x8000,7);
    for (unsigned mask=0;mask<64;mask++) {
        setup[1]=mask; setup[2]=0; gfx(0,setup,3); gfx(2,NULL,0); renderer_begin_frame(colors);
        renderer_layers(0,line,cov);
        unsigned expected=mask&32 ? test_color>>4 : mask&16 ? 7 : mask&8 ? 6 :
                          mask&4 ? 0x3d : 0x2d;
        assert(!!cov[0]==!!(mask&62));
        if (cov[0]) assert(((uint8_t*)line)[0]==expected);
    }
    setup[1]=35; setup[2]=1; gfx(0,setup,3);
    uint8_t scroll[]={0,255,1,255,1}; gfx(1,scroll,5);
    gfx(2,NULL,0); renderer_begin_frame(colors); renderer_layers(2,line,cov);
    assert(!cov[0] && cov[1] && ((uint8_t*)line)[1]==0x2d);
    // Transparent HUD: only glyph ink covers L0 (including black ink).
    uint8_t glyph[]={27,4,'X',128,128,128,128,128,128,128,128};
    send(glyph,sizeof(glyph)); video_memory_clear(0xf0); video_memory_set_character(0,'X');
    renderer_layers(VGA_ACTIVE_TOP_BORDER,line,cov);
    assert(cov[0] && ((uint8_t*)line)[0]==0 && !cov[1]);
    setup[0]=1; setup[1]=16; setup[2]=1;
    gfx(0,setup,3); gfx(2,NULL,0); renderer_begin_frame(colors);
    upload_mono(128,20,0,0x8000,6);
    const uint8_t transform[] = {27,11,128,32,32,1};
    send(transform,sizeof(transform));
    renderer_layers(0,line,cov);
    assert(!cov[20] && cov[50] && cov[51]);
    assert(((uint8_t *)line)[50]==6 && ((uint8_t *)line)[51]==6);
    // Packed tile uploads (including odd byte offsets) and sub-tile scrolling
    // must preserve covered pixels from the lower layer under transparent ink.
    uint8_t pattern[] = {0x01,0xf0,0x90,0x0d};
    seek(3,0); gfx(4,pattern,1); gfx(4,pattern+1,3);
    seek(3,0);
    for (unsigned i=0;i<4;i++) { gfx(5,NULL,0); assert(layers_response(2)==pattern[i]); }
    const unsigned ids[]={255,256,512,768,1023};
    for (unsigned i=0;i<sizeof(ids)/sizeof(ids[0]);i++) {
        uint8_t first=(uint8_t)((i+1)<<4);
        seek(3,ids[i]*32u); gfx(4,&first,1);
        assert(layers_response(1)==GFX_OK);
        uint8_t entry[]={(uint8_t)ids[i],(uint8_t)(((ids[i]>>8)<<4)|15)};
        for (unsigned bg=0;bg<2;bg++) {
            seek(bg+1,0); gfx(4,entry,2); assert(layers_response(1)==GFX_OK);
            seek(bg+1,0); gfx(5,NULL,0); assert(layers_response(2)==entry[0]);
            gfx(5,NULL,0); assert(layers_response(2)==entry[1]);
            v.x[bg]=0; v.y[bg]=0;
            memset(line,0x72,sizeof(line)); memset(cov,0,320);
            layers_draw_bg(bg,0,&v,(uint8_t *)line,cov);
            assert(cov[0] && ((uint8_t *)line)[0]==0xf1+i);
        }
    }
    uint8_t invalid_cell[]={0,64};
    seek(1,0); gfx(4,invalid_cell,2);
    assert(layers_response(1)==GFX_INVALID);
    seek(1,0); gfx(5,NULL,0); assert(layers_response(2)==255);
    gfx(5,NULL,0); assert(layers_response(2)==63);
    uint8_t end[]={0xab,0xcd};
    seek(3,1024u*32u-1); gfx(4,end,2); assert(layers_response(1)==GFX_INVALID);
    gfx(4,end,1); assert(layers_response(1)==GFX_OK);
    seek(3,1024u*32u-1); gfx(5,NULL,0);
    assert(layers_response(1)==GFX_OK && layers_response(2)==0xab);
    gfx(5,NULL,0); assert(layers_response(1)==GFX_INVALID);
    seek(3,1024u*32u); assert(layers_response(1)==GFX_INVALID);
    uint8_t cells[128];
    for (unsigned i=0;i<64;i++) { cells[i*2]=0; cells[i*2+1]=(uint8_t)(i%16); }
    seek(1,0); gfx(4,cells,sizeof(cells));
    v.y[0]=0;
    for (unsigned phase=504;phase<512;phase++) {
        v.x[0]=(uint16_t)phase;
        memset(line,0x72,sizeof(line)); memset(cov,0,320);
        layers_draw_bg(0,0,&v,(uint8_t *)line,cov);
        for (unsigned i=0;i<320;i++) {
            unsigned sx=(phase+i)&511, pair=pattern[(sx&7)/2];
            unsigned ink=(sx&1) ? pair&15 : pair>>4;
            assert(cov[i]==!!ink);
            assert(((uint8_t *)line)[i]==(ink ? 16*((sx/8)%16)+ink : 0x72));
        }
    }
    // Oversized payload, including ESC bytes, must not leak into the terminal.
    uint8_t oversized[255];
    memset(oversized,27,sizeof(oversized));
    gfx(4,oversized,sizeof(oversized));
    assert(layers_response(1)==GFX_INVALID);
    gfx(2,NULL,0); assert(layers_response(1)==GFX_OK);
    setup[0]=1; gfx(0,setup,3);
    gfx(7,rect,10); layers_step();
    gfx(3,cell,2);
    assert(layers_response(1)==GFX_BUSY);
    const uint8_t interrupted[]={27,8,4,128,27};
    send(interrupted,sizeof(interrupted));
    sprites_reset();
    layers_reset(); assert(layers_frame().mode==0 && layers_response(0)==255);
    assert(layers_response(1)==GFX_OK && !graphics_receive_byte('A'));
    gfx(0,setup,3); gfx(2,NULL,0); assert(layers_frame().mode==1);
}

// A distinct signature at offsets 0 and 1 proves that no two tile IDs alias.
static uint8_t atlas_byte(unsigned id, unsigned offset)
{
    if (offset == 0) return (uint8_t)id;
    if (offset == 1) return (uint8_t)(0xa0u | (id >> 8));
    return (uint8_t)(id * 37u + (id >> 8) * 19u + offset * 23u);
}

static unsigned atlas_map_id(unsigned bg, unsigned x, unsigned y)
{
    unsigned id = (y * 64u + x) % PICOVGA_TILE_COUNT;
    return bg ? PICOVGA_TILE_COUNT - 1u - id : id;
}

static void test_full_atlas(void)
{
    uint8_t tile[32], row[128], line[320], coverage[320];
    layers_init();
    // Write ALL tiles before reading ANY of them to catch address aliasing.
    for (unsigned id = 0; id < PICOVGA_TILE_COUNT; ++id) {
        for (unsigned b = 0; b < sizeof(tile); ++b) tile[b] = atlas_byte(id, b);
        seek(3, id * sizeof(tile)); gfx(4, tile, sizeof(tile));
        assert(layers_response(1) == GFX_OK);
    }
    seek(3, 0);
    for (unsigned id = 0; id < PICOVGA_TILE_COUNT; ++id) {
        for (unsigned b = 0; b < sizeof(tile); ++b) {
            gfx(5, NULL, 0);
            assert(layers_response(1) == GFX_OK);
            assert(layers_response(2) == atlas_byte(id, b));
        }
    }
    gfx(5, NULL, 0); assert(layers_response(1) == GFX_INVALID);
    for (unsigned bg = 0; bg < 2; ++bg) {
        for (unsigned y = 0; y < 64; ++y) {
            for (unsigned x = 0; x < 64; ++x) {
                unsigned id = atlas_map_id(bg, x, y);
                row[2*x] = (uint8_t)id;
                row[2*x+1] = (uint8_t)(((id >> 8) << 4) | ((x + y) & 15u));
            }
            seek(bg + 1, y * sizeof(row)); gfx(4, row, sizeof(row));
            assert(layers_response(1) == GFX_OK);
        }
    }
    // Both maps, every tile ID and palette, transparency, wraparound and the
    // unaligned path must all agree with a per-pixel reference calculation.
    const unsigned offsets[] = {0, 1, 7, 192, 511};
    for (unsigned bg = 0; bg < 2; ++bg) {
        for (unsigned k = 0; k < sizeof(offsets)/sizeof(offsets[0]); ++k) {
            LayerView view = {0};
            view.x[bg] = offsets[k]; view.y[bg] = offsets[k];
            for (unsigned y = 0; y < 512; ++y) {
                unsigned sy = (y + view.y[bg]) & 511u;
                memset(line, 0x73, sizeof(line)); memset(coverage, 0, sizeof(coverage));
                layers_draw_bg(bg, y, &view, line, coverage);
                for (unsigned x = 0; x < sizeof(line); ++x) {
                    unsigned sx = (x + view.x[bg]) & 511u;
                    unsigned id = atlas_map_id(bg, sx / 8, sy / 8);
                    unsigned raw = atlas_byte(id, (sy & 7u)*4 + (sx & 7u)/2);
                    unsigned ink = (sx & 1u) ? raw & 15u : raw >> 4;
                    unsigned palette = (sx / 8 + sy / 8) & 15u;
                    assert(coverage[x] == !!ink);
                    assert(line[x] == (ink ? palette * 16u + ink : 0x73u));
                }
            }
        }
    }
}

static void test_tile_atlas_scene(void)
{
    const unsigned ids[] = {0, 255, 256, 511, 512, 767, 768, 1023};
    const uint8_t patterns[] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x71};
    RenderLine line;
    uint8_t coverage[320], row[80], tile[32];
    uint16_t colors[256];
    uint32_t words[215];

    layers_init(); sprites_reset(); text_palette_reset();
    for (unsigned i = 0; i < 8; ++i) {
        memset(tile, patterns[i], sizeof(tile));
        seek(3, ids[i] * 32); gfx(4, tile, sizeof(tile));
        assert(layers_response(1) == GFX_OK);
    }
    for (unsigned bg = 0; bg < 2; ++bg) {
        for (unsigned x = 0; x < 40; ++x) {
            unsigned i = bg ? 7 - x / 5 : x / 5;
            row[2*x] = (uint8_t)ids[i];
            row[2*x+1] = (uint8_t)((ids[i] >> 8) << 4);
        }
        for (unsigned y = 0; y < 30; ++y) {
            seek(bg + 1, y * 128); gfx(4, row, sizeof(row));
            assert(layers_response(1) == GFX_OK);
        }
        uint8_t setup[] = {1, (uint8_t)(2u << bg), 0};
        gfx(0, setup, sizeof(setup)); gfx(2, NULL, 0);
        renderer_begin_frame(colors);
        LayerView view = renderer_view();
        assert(view.mode == 1 && view.mask == (2u << bg));
        for (unsigned y = 0; y < 480; y += 2) {
            renderer_layers(y, line, coverage);
            layers_pack_lowres(&view, y, (const uint8_t *)line, coverage, colors, colors[0], words);
            for (unsigned x = 0; x < 320; ++x) {
                unsigned i = bg ? 7 - x / 40 : x / 40;
                unsigned ink = x % 2 ? patterns[i] & 15 : patterns[i] >> 4;
                assert(coverage[x] && sample(words, x) == colors[ink]);
            }
        }
    }
}

#ifndef PICOVGA_RP2040
static void test_text80(void)
{
    uint16_t colors[PALETTE_COLORS];
    RenderLine80 line;
    uint32_t packed[TEXT80_LINE_WORDS];
    const uint8_t glyph[8] = {0x81,0,0,0,0,0,0,0};
    layers_reset();
    text_palette_reset();
    video_memory_select_columns(TEXT80_COLUMNS, 0x07);
    assert(video_memory_columns() == 80 && video_memory_size() == 2000);
    assert(video_memory_get_character(1999) == ' ');
    video_memory_define_glyph('Z', glyph);
    video_memory_set_character(79, 'Z');
    video_memory_set_attribute(79, 0x21);
    video_memory_set_character(1999, 'Z');
    video_memory_set_attribute(1999, 0x43);
    renderer_begin_frame(colors);
    assert(renderer_text80());
    renderer_render_text80(VGA_ACTIVE_TOP_BORDER, line);
    const uint8_t *pixels = (const uint8_t *)line;
    assert(pixels[632] == 1 && pixels[633] == 2 && pixels[638] == 2 && pixels[639] == 1);
    vga_pack_indices80(pixels, colors, packed);
    assert(sample(packed,632) == colors[1] && sample(packed,639) == colors[1]);
    assert((packed[TEXT80_LINE_WORDS-1] >> 9) == 0);
    renderer_render_text80(VGA_ACTIVE_TOP_BORDER + 24*16, line);
    assert(pixels[639] == 3 && pixels[638] == 4);
    video_memory_scroll(7);
    assert(video_memory_get_character(1919) == 'Z');
    assert(video_memory_get_character(1999) == ' ');
    video_memory_select_columns(TEXT_COLUMNS, 7);
    assert(renderer_text80()); /* geometry is latched at frame start */
    renderer_begin_frame(colors);
    assert(!renderer_text80() && video_memory_size() == 1000);
    assert(video_memory_get_character(1999) == 0);
    video_memory_restore_glyph('Z');
}
#endif

int main(void)
{
#ifndef PICOVGA_RP2040
    test_text80();
#endif
    video_memory_clear(0);
    test_color_clipping_and_transparency();
    test_mono_clipping_and_priority();
    test_all_color_pairs();
    test_partial_sprite_upload();
    test_sixteen_sprites_and_invalid_packet();
    test_glyph_upload_and_restore();
    test_full_sprite_id_range();
    test_text_palette();
    test_sprite_palettes();
    test_sprite_transform();
    test_sprite_collision();
    test_register_window();
    test_device_dispatch();
    test_layers();
    test_tile_atlas_scene();
    test_full_atlas();
    test_band_membership();
    puts("Graphics tests passed");
    return 0;
}
