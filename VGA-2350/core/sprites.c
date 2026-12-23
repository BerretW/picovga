#include "sprites.h"

#include <stddef.h>

#include "video_memory.h"

static SpriteState sprite_state;

#ifdef PICOVGA_256_SPRITES
// One byte per eight consecutive IDs. Core 0 owns all writes.
static volatile uint8_t bands[(LOGICAL_HEIGHT + SPRITE_SIZE - 1) / SPRITE_SIZE][SPRITE_COUNT / 8];

const volatile uint8_t *sprites_get_band(uint16_t y)
{
    return bands[y / SPRITE_SIZE];
}

static void mark_bands(uint8_t id, uint32_t config, bool present)
{
    if (!(config & SPRITE_ENABLED)) return;
    unsigned int y = (config >> SPRITE_Y_SHIFT) & 255u;
    unsigned int last = y + SPRITE_SIZE - 1u;
    if (last >= LOGICAL_HEIGHT) last = LOGICAL_HEIGHT - 1u;
    uint8_t bit = 1u << (id & 7u);
    for (unsigned int i = y / SPRITE_SIZE; i <= last / SPRITE_SIZE; ++i) {
        if (present) bands[i][id / 8] |= bit;
        else bands[i][id / 8] &= (uint8_t)~bit;
    }
}
#endif

static bool valid_sprite_id(unsigned int id)
{
    return id < SPRITE_COUNT;
}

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
                           (nibble_mask[data & 0x0Fu] << 12);
        span->mask = pattern * 7u;
        span->pixels = pattern * (sprite_state.receiver_data[4] & 7u);
    } else if (sprite_state.receiver_opcode == 0x03u &&
               offset >= 4u && offset < 4u + SPRITE_COLOR_BYTES) {
        uint8_t index = offset - 4u;
        uint8_t pair = index % 4u;
        uint8_t shift = pair * 6u;
        uint16_t value = color_pairs[data];
        volatile SpriteSpan *span =
            &sprite_state.spans[id][bank][index / 8u][(index / 4u) % 2u];
        uint32_t pixels = (uint32_t)(value & 0x3Fu) << shift;
        uint32_t mask = (uint32_t)(value >> 6) << shift;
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
#ifdef PICOVGA_256_SPRITES
    mark_bands(id, sprite_state.config[id], false);
#endif
    sprite_state.config[id] = config;
#ifdef PICOVGA_256_SPRITES
    mark_bands(id, config, true);
#endif
}

SpriteStatus sprites_move(uint8_t id, uint16_t x, uint8_t y, bool visible)
{
    if (!valid_sprite_id(id)) return SPR_INVALID_ID;
    if (x >= LOGICAL_WIDTH || y >= LOGICAL_HEIGHT) return SPR_INVALID_POSITION;
    uint32_t config = sprite_state.config[id] &
        (SPRITE_BANK | SPRITE_MULTICOLOR | (7u << SPRITE_COLOR_SHIFT));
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
    if (sprite_state.receiver_opcode == 0x01u) {
        config |= (uint32_t)(sprite_state.receiver_data[4] & 0x07u) <<
                  SPRITE_COLOR_SHIFT;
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
            } else {
                sprite_state.receiver_state = SPRITE_RX_IDLE;
                return true;
            }
            sprite_state.receiver_opcode = data;
            sprite_state.receiver_offset = 0;
            sprite_state.receiver_state = SPRITE_RX_PAYLOAD;
            return true;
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
    for (unsigned int id = 0; id < SPRITE_COUNT; id++) {
#ifdef PICOVGA_256_SPRITES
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
