#include "video_memory.h"

#include <string.h>

static VideoMemory video_memory;
static GlyphMemory glyph_memory;

void video_memory_clear(uint8_t attribute)
{
    memset(video_memory.character, ' ', VRAM_SIZE);
    memset(video_memory.attribute, attribute, CRAM_SIZE);
}

void video_memory_scroll(uint8_t attribute)
{
    memmove(&video_memory.character[0], &video_memory.character[TEXT_COLUMNS],
            VRAM_SIZE - TEXT_COLUMNS);
    memset(&video_memory.character[VRAM_SIZE - TEXT_COLUMNS], ' ', TEXT_COLUMNS);
    memmove(&video_memory.attribute[0], &video_memory.attribute[TEXT_COLUMNS],
            CRAM_SIZE - TEXT_COLUMNS);
    memset(&video_memory.attribute[CRAM_SIZE - TEXT_COLUMNS], attribute, TEXT_COLUMNS);
}

uint8_t video_memory_get_character(uint16_t address)
{
    return address < VRAM_SIZE ? video_memory.character[address] : 0u;
}

void video_memory_set_character(uint16_t address, uint8_t character)
{
    if (address < VRAM_SIZE) {
        video_memory.character[address] = character;
    }
}

uint8_t video_memory_get_attribute(uint16_t address)
{
    return address < VRAM_SIZE ? video_memory.attribute[address] : 0u;
}

void video_memory_set_attribute(uint16_t address, uint8_t attribute)
{
    if (address < VRAM_SIZE) {
        video_memory.attribute[address] = attribute;
    }
}

uint8_t *video_memory_character_row(uint8_t row)
{
    return &video_memory.character[(uint16_t)row * TEXT_COLUMNS];
}

uint8_t *video_memory_attribute_row(uint8_t row)
{
    return &video_memory.attribute[(uint16_t)row * TEXT_COLUMNS];
}

VideoMemory *video_memory_get(void)
{
    return &video_memory;
}

void video_memory_define_glyph(uint8_t character, const uint8_t *rows)
{
    uint8_t bank = (glyph_memory.selection[character] ^ 1u) & 1u;
    for (uint8_t row = 0; row < GLYPH_HEIGHT; row++) {
        glyph_memory.bitmap[character][bank][row] = rows[row];
    }
    glyph_memory.selection[character] = 0x80u | bank;
}

void video_memory_restore_glyph(uint8_t character)
{
    glyph_memory.selection[character] = 0u;
}

void video_memory_reset_glyphs(void)
{
    for (uint16_t character = 0; character < 256u; character++) {
        glyph_memory.selection[character] = 0u;
    }
}

const GlyphMemory *video_memory_glyphs(void)
{
    return &glyph_memory;
}
