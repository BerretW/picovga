#ifndef PICOVGA_CORE_VIDEO_MEMORY_H
#define PICOVGA_CORE_VIDEO_MEMORY_H

#include <stdint.h>

#include "../config/video_config.h"

typedef struct {
    uint8_t character[VRAM_SIZE];
    uint8_t attribute[CRAM_SIZE];
} VideoMemory;

typedef struct {
    volatile uint8_t bitmap[256][2][GLYPH_HEIGHT];
    volatile uint8_t selection[256];
} GlyphMemory;

/** Clear character and color memory. Core 0 owns writes. */
void video_memory_clear(uint8_t attribute);
/* Native 80-column mode is RP2350 only. Switching clears the destination. */
uint8_t video_memory_columns(void);
uint16_t video_memory_size(void);
void video_memory_select_columns(uint8_t columns, uint8_t attribute);
#ifndef PICOVGA_RP2040
uint8_t *video_memory_text80_character_row(uint8_t row);
uint8_t *video_memory_text80_attribute_row(uint8_t row);
#endif
void video_memory_scroll(uint8_t attribute);
uint8_t video_memory_get_character(uint16_t address);
void video_memory_set_character(uint16_t address, uint8_t character);
uint8_t video_memory_get_attribute(uint16_t address);
void video_memory_set_attribute(uint16_t address, uint8_t attribute);
uint8_t *video_memory_character_row(uint8_t row);
uint8_t *video_memory_attribute_row(uint8_t row);
VideoMemory *video_memory_get(void);
void video_memory_define_glyph(uint8_t character, const uint8_t *rows);
void video_memory_restore_glyph(uint8_t character);
void video_memory_reset_glyphs(void);
const GlyphMemory *video_memory_glyphs(void);

#endif
