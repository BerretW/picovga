#include "sprites.h"

#include <stddef.h>

static SpriteState sprite_state;

static void sprite_apply_packet(void)
{
    uint32_t config;
    uint16_t x;
    uint8_t id = sprite_state.receiver_data[0];
    uint8_t high_x = sprite_state.receiver_data[2];
    uint8_t bank;
    if (id >= SPRITE_COUNT || high_x > 1u) return;
    x = (uint16_t)sprite_state.receiver_data[1] |
        ((uint16_t)high_x << 8);
    if (x >= LOGICAL_WIDTH ||
        sprite_state.receiver_data[3] >= LOGICAL_HEIGHT) return;

    if (sprite_state.receiver_opcode == 0x01u ||
        sprite_state.receiver_opcode == 0x03u) {
        uint8_t bitmap_offset =
            (sprite_state.receiver_opcode == 0x01u) ? 5u : 4u;
        uint8_t bitmap_size =
            (sprite_state.receiver_opcode == 0x01u) ?
            SPRITE_MONO_BYTES : SPRITE_COLOR_BYTES;
        config = sprite_state.config[id];
        bank = (uint8_t)(((config & SPRITE_BANK) == 0u) ? 1u : 0u);
        for (uint16_t i = 0; i < bitmap_size; i++) {
            sprite_state.bitmap[id][bank][i] =
                sprite_state.receiver_data[bitmap_offset + i];
        }
        config = (uint32_t)x |
                 ((uint32_t)sprite_state.receiver_data[3] << SPRITE_Y_SHIFT) |
                 (bank ? SPRITE_BANK : 0u);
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
        sprite_state.config[id] = config;
    } else {
        config = sprite_state.config[id];
        config &= SPRITE_BANK | SPRITE_MULTICOLOR |
                  (0x07u << SPRITE_COLOR_SHIFT);
        config |= (uint32_t)x |
                  ((uint32_t)sprite_state.receiver_data[3] << SPRITE_Y_SHIFT);
        if (sprite_state.receiver_data[4] != 0u) {
            config |= SPRITE_ENABLED;
        }
        sprite_state.config[id] = config;
    }
}

bool sprites_receive_byte(uint8_t data)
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
            } else {
                sprite_state.receiver_state = SPRITE_RX_IDLE;
                return true;
            }
            sprite_state.receiver_opcode = data;
            sprite_state.receiver_offset = 0;
            sprite_state.receiver_state = SPRITE_RX_PAYLOAD;
            return true;
        case SPRITE_RX_PAYLOAD:
            sprite_state.receiver_data[sprite_state.receiver_offset++] = data;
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
    for (uint8_t id = 0; id < SPRITE_COUNT; id++) {
        sprite_state.config[id] = 0u;
    }
}

uint32_t sprites_get_config(uint8_t id)
{
    return id < SPRITE_COUNT ? sprite_state.config[id] : 0u;
}

uint8_t sprites_get_bitmap_byte(uint8_t id, uint8_t bank, uint16_t offset)
{
    if (id >= SPRITE_COUNT || bank >= 2u || offset >= SPRITE_COLOR_BYTES) {
        return 0u;
    }
    return sprite_state.bitmap[id][bank][offset];
}
