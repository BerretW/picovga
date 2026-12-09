#ifndef PICOVGA_CORE_VIDEO_MEMORY_H
#define PICOVGA_CORE_VIDEO_MEMORY_H

#include <stdint.h>

#include "../config/video_config.h"

typedef struct {
    uint8_t character[VRAM_SIZE];
    uint8_t attribute[CRAM_SIZE];
} VideoMemory;

/** Clear character and color memory. Core 0 owns writes. */
void video_memory_clear(uint8_t attribute);
void video_memory_scroll(uint8_t attribute);
uint8_t video_memory_get_character(uint16_t address);
void video_memory_set_character(uint16_t address, uint8_t character);
uint8_t video_memory_get_attribute(uint16_t address);
void video_memory_set_attribute(uint16_t address, uint8_t attribute);
uint8_t *video_memory_character_row(uint8_t row);
uint8_t *video_memory_attribute_row(uint8_t row);
VideoMemory *video_memory_get(void);

#endif
