#ifndef PICOVGA_CORE_REGISTERS_H
#define PICOVGA_CORE_REGISTERS_H

#include <stdbool.h>
#include <stdint.h>

#include "../config/video_config.h"

typedef enum {
    REG_DATA_STATUS = 0,
    REG_VRAM_ADDR_LOW,
    REG_VRAM_ADDR_HIGH,
    REG_VRAM_DATA,
    REG_CURSOR_X,
    REG_CURSOR_Y,
    REG_COLOR,
    REG_CONTROL,
    REG_SPR_ID = 8, REG_SPR_X_LO, REG_SPR_X_HI, REG_SPR_Y,
    REG_SPR_VISIBLE, REG_SPR_APPLY_STATUS, REG_SPR_MAX_ID, REG_API_ID
} RegisterId;

#define TEXT_INDEX_MASK 0x0fu

/* Attribute: foreground in the low nibble, background in the high one. */
static inline uint8_t text_attribute(uint8_t color, bool reverse)
{
    return reverse ? (uint8_t)((color << 4) | (color >> 4)) : color;
}

typedef struct {
    volatile uint8_t cursor_x;
    volatile uint8_t cursor_y;
    volatile uint8_t color;
    volatile uint8_t control;
    volatile uint16_t vram_address;
    volatile bool vram_select_color;
    volatile uint32_t frame_count;
} RegisterState;

/** Initialize register state and the size-aligned DMA read table. */
void registers_init(void);
void registers_write(uint8_t register_id, uint8_t data);
void registers_reset(void);
void registers_sync_vram(void);
void registers_sync_cursor(void);
void registers_set_status(uint32_t status);
void registers_set_frame_status(uint16_t next_line);
void registers_poll_vram_dma_increment(int dma_channel);
void registers_poll_graphics(void);
void registers_poll_storage(void);
void registers_refresh_response(void);
/* ESC $0E: show logical register 8-15 on REG_VRAM_DATA until VRAM address write. */
void registers_open_window(uint8_t register_id);
volatile uint32_t *registers_read_table(void);
void registers_enable_pio_read_cache(void);
void registers_advance_vram_read(void);

uint8_t registers_get_cursor_x(void);
uint8_t registers_get_cursor_y(void);
uint8_t registers_get_color(void);
uint8_t registers_get_control(void);
uint32_t registers_get_frame_count(void);
void registers_increment_frame_count(void);
void registers_set_cursor(uint8_t cursor_x, uint8_t cursor_y);
void registers_set_cursor_x(uint8_t cursor_x);
void registers_set_cursor_y(uint8_t cursor_y);
void registers_set_color(uint8_t color);
void registers_set_control(uint8_t control);
void registers_clear_screen(void);
uint16_t registers_get_vram_address(void);

#endif
