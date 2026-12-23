#include "sprites.h"

#include <stddef.h>

#include "video_memory.h"
#include "text_palette.h"
#include "layers.h"
static SpriteState sprite_state;
#ifdef PICOVGA_PGA2350
#include "storage.h"
#include "../hardware/audio.h"
static uint8_t device_group;
static uint8_t transform_status;
static uint8_t collision_status;

static void dispatch_device(void)
{
    if (device_group == 9)
        audio_command(sprite_state.receiver_opcode, sprite_state.receiver_data, sprite_state.receiver_size);
    else
        storage_command(sprite_state.receiver_opcode, sprite_state.receiver_data, sprite_state.receiver_size);
}
#endif

#ifdef PICOVGA_PGA2350
// One byte per eight consecutive IDs. Core 0 owns all writes.
static volatile uint8_t bands[(LOGICAL_HEIGHT + SPRITE_SIZE - 1) / SPRITE_SIZE][SPRITE_COUNT / 8];

const volatile uint8_t *sprites_get_band(uint16_t y)
{
    return bands[y / SPRITE_SIZE];
}

#if defined(__GNUC__)
/* Keep the band update compact; it runs on core 0, not the scanline path. */
__attribute__((noinline, noclone, optimize("Os")))
#endif
static void mark_bands(uint8_t id, uint32_t config, bool present)
{
    if (!(config & SPRITE_ENABLED)) return;
    unsigned int y = (config >> SPRITE_Y_SHIFT) & 255u;
    unsigned int scale = (config & SPRITE_SCALE_Y_MASK) >> SPRITE_SCALE_Y_SHIFT;
    unsigned int height = scale == 1u ? 8u : scale == 2u ? 32u : 16u;
    unsigned int last = y + height - 1u;
    if (last >= LOGICAL_HEIGHT) last = LOGICAL_HEIGHT - 1u;
    uint8_t bit = 1u << (id & 7u);
    for (unsigned int i = y / SPRITE_SIZE; i <= last / SPRITE_SIZE; ++i) {
        if (present) bands[i][id / 8] |= bit;
        else bands[i][id / 8] &= (uint8_t)~bit;
    }
}

uint8_t sprites_transform_status(void) { return transform_status; }
uint8_t sprites_collision_status(void) { return collision_status; }

static int sprite_scale(uint8_t size)
{
    if (size == 16u) return 0;
    if (size == 8u) return 1;
    if (size == 32u) return 2;
    return -1;
}

static unsigned sprite_extent(uint32_t config, unsigned shift)
{
    unsigned scale = (config >> shift) & 3u;
    return scale == 1u ? 8u : scale == 2u ? 32u : 16u;
}

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
/* The on-demand query is not part of scanout; keep it in flash. */
__attribute__((noinline, section(".flashdata.sprite_collision")))
#endif
static bool sprites_overlap(uint8_t first, uint8_t second)
{
    if (first == second) return false;
    uint32_t a = sprite_state.config[first], b = sprite_state.config[second];
    if (!(a & SPRITE_ENABLED) || !(b & SPRITE_ENABLED)) return false;

    unsigned ax = a & SPRITE_X_MASK;
    unsigned ay = (a >> SPRITE_Y_SHIFT) & 0xffu;
    unsigned bx = b & SPRITE_X_MASK;
    unsigned by = (b >> SPRITE_Y_SHIFT) & 0xffu;
    unsigned ar = ax + sprite_extent(a, SPRITE_SCALE_X_SHIFT);
    unsigned ab = ay + sprite_extent(a, SPRITE_SCALE_Y_SHIFT);
    unsigned br = bx + sprite_extent(b, SPRITE_SCALE_X_SHIFT);
    unsigned bb = by + sprite_extent(b, SPRITE_SCALE_Y_SHIFT);

    unsigned left = ax > bx ? ax : bx, right = ar < br ? ar : br;
    unsigned top = ay > by ? ay : by, bottom = ab < bb ? ab : bb;
    if (left >= right || top >= bottom) return false;

    for (unsigned y = top; y < bottom; ++y) {
        unsigned ra = sprite_source_coord(y - ay, (a & SPRITE_SCALE_Y_MASK) >> SPRITE_SCALE_Y_SHIFT, a & SPRITE_MIRROR_Y);
        unsigned rb = sprite_source_coord(y - by, (b & SPRITE_SCALE_Y_MASK) >> SPRITE_SCALE_Y_SHIFT, b & SPRITE_MIRROR_Y);
        const volatile SpriteSpan *sa = sprite_state.spans[first][!!(a & SPRITE_BANK)][ra];
        const volatile SpriteSpan *sb = sprite_state.spans[second][!!(b & SPRITE_BANK)][rb];
        for (unsigned x = left; x < right; ++x) {
            unsigned ca = sprite_source_coord(x - ax, (a & SPRITE_SCALE_X_MASK) >> SPRITE_SCALE_X_SHIFT, a & SPRITE_MIRROR_X);
            unsigned cb = sprite_source_coord(x - bx, (b & SPRITE_SCALE_X_MASK) >> SPRITE_SCALE_X_SHIFT, b & SPRITE_MIRROR_X);
            if ((sa[ca / 8].mask >> (4 * (ca % 8))) &
                (sb[cb / 8].mask >> (4 * (cb % 8))) & 15u) return true;
        }
    }
    return false;
}
#endif

static bool valid_sprite_id(unsigned int id)
{
    return id < SPRITE_COUNT;
}

#ifdef PICOVGA_PGA2350
enum { pixel_bits = 4, pixel_mask = 15 };
static const uint32_t nibble_mask[16] = {
    0, 0x1000, 0x0100, 0x1100, 0x0010, 0x1010, 0x0110, 0x1110,
    1, 0x1001, 0x0101, 0x1101, 0x0011, 0x1011, 0x0111, 0x1111
};
#define COLOR_PAIR(left, right) \
    ((left) | ((right) << 4) | ((left) ? 0x0f00 : 0) | ((right) ? 0xf000 : 0))
#else
enum { pixel_bits = 3, pixel_mask = 7 };
static const uint32_t nibble_mask[16] = {
    0x000u, 0x200u, 0x040u, 0x240u,
    0x008u, 0x208u, 0x048u, 0x248u,
    0x001u, 0x201u, 0x041u, 0x241u,
    0x009u, 0x209u, 0x049u, 0x249u
};

/* Two 3-bit pixels occupy bits 0-5; their transparency mask is in bits 6-11. */
#define COLOR_PAIR(left, right) \
    (((left) >= 1 && (left) <= 8 ? (left) - 1 + (7 << 6) : 0) | \
     ((right) >= 1 && (right) <= 8 ? ((right) - 1) * 8 + (7 << 9) : 0))
#endif
#define COLOR_ROW(left) \
    COLOR_PAIR(left, 0), COLOR_PAIR(left, 1), COLOR_PAIR(left, 2), \
    COLOR_PAIR(left, 3), COLOR_PAIR(left, 4), COLOR_PAIR(left, 5), \
    COLOR_PAIR(left, 6), COLOR_PAIR(left, 7), COLOR_PAIR(left, 8), \
    COLOR_PAIR(left, 9), COLOR_PAIR(left, 10), COLOR_PAIR(left, 11), \
    COLOR_PAIR(left, 12), COLOR_PAIR(left, 13), COLOR_PAIR(left, 14), \
    COLOR_PAIR(left, 15)

static const uint16_t color_pairs[256] = {
    COLOR_ROW(0), COLOR_ROW(1), COLOR_ROW(2), COLOR_ROW(3),
    COLOR_ROW(4), COLOR_ROW(5), COLOR_ROW(6), COLOR_ROW(7),
    COLOR_ROW(8), COLOR_ROW(9), COLOR_ROW(10), COLOR_ROW(11),
    COLOR_ROW(12), COLOR_ROW(13), COLOR_ROW(14), COLOR_ROW(15)
};

#undef COLOR_ROW
#undef COLOR_PAIR

static void sprite_receive_bitmap_byte(uint8_t offset, uint8_t data)
{
    uint8_t id = sprite_state.receiver_data[0];
    if (!valid_sprite_id(id)) return;

    uint8_t bank = sprite_state.receiver_bank;
    if (sprite_state.receiver_opcode == 0x01u &&
        offset >= 5u && offset < 5u + SPRITE_MONO_BYTES) {
        uint8_t index = offset - 5u;
        volatile SpriteSpan *span =
            &sprite_state.spans[id][bank][index / 2u][index % 2u];
        uint32_t pattern = nibble_mask[data >> 4] |
                           (nibble_mask[data & 0x0Fu] << (4 * pixel_bits));
        span->mask = pattern * pixel_mask;
        span->pixels = pattern * (sprite_state.receiver_data[4] & pixel_mask);
    } else if (sprite_state.receiver_opcode == 0x03u &&
               offset >= 4u && offset < 4u + SPRITE_COLOR_BYTES) {
        uint8_t index = offset - 4u;
        uint8_t pair = index % 4u;
        uint8_t shift = pair * (2 * pixel_bits);
        uint16_t value = color_pairs[data];
        volatile SpriteSpan *span =
            &sprite_state.spans[id][bank][index / 8u][(index / 4u) % 2u];
        uint32_t pixels = (uint32_t)(value & ((1u << (2 * pixel_bits)) - 1u)) << shift;
        uint32_t mask = (uint32_t)(value >> (2 * pixel_bits)) << shift;
        if (pair == 0u) {
            span->mask = mask;
            span->pixels = pixels;
        } else {
            span->mask |= mask;
            span->pixels |= pixels;
        }
    }
}

static void sprite_publish(uint8_t id, uint32_t config)
{
#ifdef PICOVGA_PGA2350
    mark_bands(id, sprite_state.config[id], false);
#endif
    sprite_state.config[id] = config;
#ifdef PICOVGA_PGA2350
    mark_bands(id, config, true);
#endif
}

SpriteStatus sprites_move(uint8_t id, uint16_t x, uint8_t y, bool visible)
{
    if (!valid_sprite_id(id)) return SPR_INVALID_ID;
    if (x >= LOGICAL_WIDTH || y >= LOGICAL_HEIGHT) return SPR_INVALID_POSITION;
    uint32_t config = sprite_state.config[id] &
        ~(SPRITE_X_MASK | (255u << SPRITE_Y_SHIFT) | SPRITE_ENABLED);
    sprite_publish(id, config | x | ((uint32_t)y << SPRITE_Y_SHIFT) |
                       (visible ? SPRITE_ENABLED : 0u));
    return SPR_OK;
}

static void sprite_apply_packet(void)
{
    uint32_t config;
    uint16_t x;
    uint8_t id = sprite_state.receiver_data[0];
    if (sprite_state.receiver_opcode == 0x04u) {
        video_memory_define_glyph(id, &sprite_state.receiver_data[1]);
        return;
    }
#ifdef PICOVGA_PGA2350
    if (sprite_state.receiver_opcode == 0x0cu) {
        uint8_t other = sprite_state.receiver_data[1];
        collision_status = sprites_overlap(id, other) ? 1u : 0u;
        return;
    }
    if (sprite_state.receiver_opcode == 0x0bu) {
        int sx = sprite_scale(sprite_state.receiver_data[1]);
        int sy = sprite_scale(sprite_state.receiver_data[2]);
        uint8_t flags = sprite_state.receiver_data[3];
        if (sx < 0 || sy < 0 || flags > 3u) {
            transform_status = 1u;
            return;
        }
        config = sprite_state.config[id] & ~SPRITE_TRANSFORM_MASK;
        config |= (uint32_t)sx << SPRITE_SCALE_X_SHIFT;
        config |= (uint32_t)sy << SPRITE_SCALE_Y_SHIFT;
        if (flags & 1u) config |= SPRITE_MIRROR_X;
        if (flags & 2u) config |= SPRITE_MIRROR_Y;
        sprite_publish(id, config);
        transform_status = 0u;
        return;
    }
    if (sprite_state.receiver_opcode == 0x07u) {
        uint8_t palette = sprite_state.receiver_data[1];
        if (palette < 16)
            sprite_state.config[id] = (sprite_state.config[id] & ~SPRITE_PALETTE_MASK) |
                                      ((uint32_t)palette << SPRITE_PALETTE_SHIFT);
        return;
    }
    if (sprite_state.receiver_opcode == 0x06u) {
        const uint8_t *p = sprite_state.receiver_data;
        text_palette_define(p[0], p[1], p[2], p[3]);
        return;
    }
#endif
    if (sprite_state.receiver_opcode == 0x05u) {
        video_memory_restore_glyph(id);
        return;
    }
    uint8_t high_x = sprite_state.receiver_data[2];
    if (!valid_sprite_id(id) || high_x > 1u) return;
    x = (uint16_t)sprite_state.receiver_data[1] |
        ((uint16_t)high_x << 8);
    if (x >= LOGICAL_WIDTH ||
        sprite_state.receiver_data[3] >= LOGICAL_HEIGHT) return;

    if (sprite_state.receiver_opcode == 0x02u) {
        sprites_move(id, x, sprite_state.receiver_data[3], sprite_state.receiver_data[4] != 0);
        return;
    }
    config = (uint32_t)x |
             ((uint32_t)sprite_state.receiver_data[3] << SPRITE_Y_SHIFT) |
             (sprite_state.receiver_bank ? SPRITE_BANK : 0u);
#ifdef PICOVGA_PGA2350
    config |= sprite_state.config[id] & (SPRITE_PALETTE_MASK | SPRITE_TRANSFORM_MASK);
#endif
    if (sprite_state.receiver_opcode == 0x01u) {
#ifndef PICOVGA_PGA2350
        config |= (uint32_t)(sprite_state.receiver_data[4] & 0x07u) <<
                  SPRITE_COLOR_SHIFT;
#endif
        if (sprite_state.receiver_data[5u + SPRITE_MONO_BYTES] != 0u) {
            config |= SPRITE_ENABLED;
        }
    } else {
        config |= SPRITE_MULTICOLOR;
        if (sprite_state.receiver_data[4u + SPRITE_COLOR_BYTES] != 0u) {
            config |= SPRITE_ENABLED;
        }
    }
    sprite_publish(id, config);
}

bool graphics_receive_byte(uint8_t data)
{
    switch (sprite_state.receiver_state) {
        case SPRITE_RX_IDLE:
            if (data == 0x1Bu) {
                sprite_state.receiver_state = SPRITE_RX_OPCODE;
                return true;
            }
            return false;
        case SPRITE_RX_OPCODE:
#ifdef PICOVGA_PGA2350
            if (data == 9 || data == 10) {
                device_group = data;
                sprite_state.receiver_state = SPRITE_RX_DEVICE_OP;
                return true;
            }
            if (data==8) {
                sprite_state.receiver_state=SPRITE_RX_LAYERS;
                return true;
            }
#endif
            if (data == 0x01u) {
                sprite_state.receiver_size = SPRITE_MONO_BYTES + 6u;
            } else if (data == 0x02u) {
                sprite_state.receiver_size = 5u;
            } else if (data == 0x03u) {
                sprite_state.receiver_size = SPRITE_COLOR_BYTES + 5u;
            } else if (data == 0x04u) {
                sprite_state.receiver_size = 1u + GLYPH_HEIGHT;
            } else if (data == 0x05u) {
                sprite_state.receiver_size = 1u;
#ifdef PICOVGA_PGA2350
            } else if (data == 0x06u) {
                sprite_state.receiver_size = 4u;
            } else if (data == 0x07u) {
                sprite_state.receiver_size = 2u;
            } else if (data == 0x0bu) {
                sprite_state.receiver_size = 4u;
            } else if (data == 0x0cu) {
                sprite_state.receiver_size = 2u;
#endif
            } else {
                sprite_state.receiver_state = SPRITE_RX_IDLE;
                return true;
            }
            sprite_state.receiver_opcode = data;
            sprite_state.receiver_offset = 0;
            sprite_state.receiver_state = SPRITE_RX_PAYLOAD;
            return true;
#ifdef PICOVGA_PGA2350
        case SPRITE_RX_DEVICE_OP:
            sprite_state.receiver_opcode = data;
            sprite_state.receiver_state = SPRITE_RX_DEVICE_SIZE;
            return true;
        case SPRITE_RX_DEVICE_SIZE:
            sprite_state.receiver_offset = 0;
            sprite_state.receiver_size = data;
            if (data) {
                sprite_state.receiver_state = SPRITE_RX_DEVICE_DATA;
            } else {
                dispatch_device();
                sprite_state.receiver_state = SPRITE_RX_IDLE;
            }
            return true;
        case SPRITE_RX_DEVICE_DATA:
            sprite_state.receiver_data[sprite_state.receiver_offset++] = data;
            if (sprite_state.receiver_offset == sprite_state.receiver_size) {
                dispatch_device();
                sprite_state.receiver_state = SPRITE_RX_IDLE;
            }
            return true;
        case SPRITE_RX_LAYERS:
            if (layers_receive(data)) sprite_state.receiver_state=SPRITE_RX_IDLE;
            return true;
#endif
        case SPRITE_RX_PAYLOAD:
            sprite_state.receiver_data[sprite_state.receiver_offset] = data;
            if (sprite_state.receiver_offset == 0u && valid_sprite_id(data)) {
                sprite_state.receiver_bank =
                    (sprite_state.config[data] & SPRITE_BANK) == 0u;
            } else {
                sprite_receive_bitmap_byte(sprite_state.receiver_offset, data);
            }
            sprite_state.receiver_offset++;
            if (sprite_state.receiver_offset >= sprite_state.receiver_size) {
                sprite_apply_packet();
                sprite_state.receiver_state = SPRITE_RX_IDLE;
            }
            return true;
    }
    sprite_state.receiver_state = SPRITE_RX_IDLE;
    return true;
}

void sprites_reset(void)
{
    sprite_state.receiver_state = SPRITE_RX_IDLE;
#ifdef PICOVGA_PGA2350
    transform_status = 0u;
    collision_status = 0u;
#endif
    for (unsigned int id = 0; id < SPRITE_COUNT; id++) {
#ifdef PICOVGA_PGA2350
        mark_bands(id, sprite_state.config[id], false);
#endif
        sprite_state.config[id] = 0u;
    }
}

uint32_t sprites_get_config(uint8_t id)
{
    return valid_sprite_id(id) ? sprite_state.config[id] : 0u;
}

const volatile uint32_t *sprites_get_configs(void)
{
    return sprite_state.config;
}

const volatile SpriteSpan *sprites_get_row(uint8_t id, uint8_t bank, uint8_t row)
{
    return sprite_state.spans[id][bank][row];
}
