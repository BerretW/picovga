#ifndef PICOVGA_TEXT_PALETTE_H
#define PICOVGA_TEXT_PALETTE_H

#include <stdint.h>

enum { TEXT_PALETTE_SIZE = 16, PALETTE_COLORS = 16 * TEXT_PALETTE_SIZE };
void text_palette_init(void);
void text_palette_reset(void);
void text_palette_select(uint8_t id);
void text_palette_define(uint8_t id, uint8_t entry, uint8_t lo, uint8_t hi);
uint8_t text_palette_snapshot(uint16_t colors[PALETTE_COLORS]);

#endif
