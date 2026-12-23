#ifndef PICOVGA_CORE_SPRITES_H
#define PICOVGA_CORE_SPRITES_H

#include <stdbool.h>
#include <stdint.h>

#include "../config/video_config.h"

typedef enum {
    SPRITE_RX_IDLE,
    SPRITE_RX_OPCODE,
    SPRITE_RX_PAYLOAD,
#ifdef PICOVGA_PGA2350
    SPRITE_RX_LAYERS,
    SPRITE_RX_DEVICE_OP,
    SPRITE_RX_DEVICE_SIZE,
    SPRITE_RX_DEVICE_DATA
#endif
} SpriteReceiverState;

typedef struct {
    uint32_t mask;
    uint32_t pixels;
} SpriteSpan;

typedef struct {
    volatile uint32_t config[SPRITE_COUNT];
    volatile SpriteSpan spans[SPRITE_COUNT][2][SPRITE_SIZE][2];
    SpriteReceiverState receiver_state;
    uint8_t receiver_opcode;
    uint8_t receiver_size;
    uint8_t receiver_offset;
    uint8_t receiver_bank;
#ifdef PICOVGA_PGA2350
    uint8_t receiver_data[UINT8_MAX];
#else
    uint8_t receiver_data[SPRITE_COLOR_BYTES + 5u];
#endif
} SpriteState;

/** Reset all sprite configuration and receiver state. */
void sprites_reset(void);
typedef enum {
    SPR_OK = 0, SPR_INVALID_ID = 1, SPR_INVALID_POSITION = 2
} SpriteStatus;
SpriteStatus sprites_move(uint8_t id, uint16_t x, uint8_t y, bool visible);
bool graphics_receive_byte(uint8_t data);
uint32_t sprites_get_config(uint8_t id);
const volatile uint32_t *sprites_get_configs(void);
#ifdef PICOVGA_PGA2350
static inline unsigned sprite_source_coord(unsigned offset, unsigned scale, bool mirror)
{
    unsigned source = scale == 1u ? offset * 2u : scale == 2u ? offset / 2u : offset;
    return mirror ? 15u - source : source;
}

const volatile uint8_t *sprites_get_band(uint16_t y);
uint8_t sprites_transform_status(void);
uint8_t sprites_collision_status(void);
#endif
const volatile SpriteSpan *sprites_get_row(uint8_t id, uint8_t bank,
                                           uint8_t row);

#endif
