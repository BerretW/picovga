#ifndef PICOVGA_CORE_SPRITES_H
#define PICOVGA_CORE_SPRITES_H

#include <stdbool.h>
#include <stdint.h>

#include "../config/video_config.h"

typedef enum {
    SPRITE_RX_IDLE,
    SPRITE_RX_OPCODE,
    SPRITE_RX_PAYLOAD
} SpriteReceiverState;

typedef struct {
    volatile uint32_t config[SPRITE_COUNT];
    volatile uint8_t bitmap[SPRITE_COUNT][2][SPRITE_COLOR_BYTES];
    SpriteReceiverState receiver_state;
    uint8_t receiver_opcode;
    uint8_t receiver_size;
    uint8_t receiver_offset;
    uint8_t receiver_data[SPRITE_COLOR_BYTES + 5u];
} SpriteState;

/** Reset all sprite configuration and receiver state. */
void sprites_reset(void);
bool sprites_receive_byte(uint8_t data);
uint32_t sprites_get_config(uint8_t id);
uint8_t sprites_get_bitmap_byte(uint8_t id, uint8_t bank, uint16_t offset);

#endif
