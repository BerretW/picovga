#include "video_memory.h"

#include <string.h>

static VideoMemory video_memory;
static GlyphMemory glyph_memory;

#ifndef PICOVGA_RP2040
static uint8_t text80_chars[TEXT80_SIZE];
static uint8_t text80_attrs[TEXT80_SIZE];
static volatile uint8_t text_columns = TEXT_COLUMNS;
#endif

uint8_t video_memory_columns(void)
{
#ifdef PICOVGA_RP2040
    return TEXT_COLUMNS;
#else
    return text_columns;
#endif
}

uint16_t video_memory_size(void)
{
    return (uint16_t)video_memory_columns() * TEXT_ROWS;
}

static uint8_t *active_chars(void)
{
#ifndef PICOVGA_RP2040
    if (text_columns == TEXT80_COLUMNS) return text80_chars;
#endif
    return video_memory.character;
}

static uint8_t *active_attrs(void)
{
#ifndef PICOVGA_RP2040
    if (text_columns == TEXT80_COLUMNS) return text80_attrs;
#endif
    return video_memory.attribute;
}

void video_memory_select_columns(uint8_t columns, uint8_t attribute)
{
#ifdef PICOVGA_RP2040
    (void)columns; (void)attribute;
#else
    if (columns != TEXT_COLUMNS && columns != TEXT80_COLUMNS) return;
    if (columns == text_columns) return;
    /* Both layouts have separate backing memory. Core 1 can finish the
       current frame in the old layout without reinterpreting row strides. */
    if (columns == TEXT80_COLUMNS) {
        memset(text80_chars, ' ', sizeof text80_chars);
        memset(text80_attrs, attribute, sizeof text80_attrs);
    } else {
        memset(video_memory.character, ' ', VRAM_SIZE);
        memset(video_memory.attribute, attribute, CRAM_SIZE);
    }
    text_columns = columns;
#endif
}

void video_memory_clear(uint8_t attribute)
{
    memset(active_chars(), ' ', video_memory_size());
    memset(active_attrs(), attribute, video_memory_size());
}

void video_memory_scroll(uint8_t attribute)
{
    uint16_t size = video_memory_size();
    uint8_t columns = video_memory_columns();
    uint8_t *chars = active_chars(), *attrs = active_attrs();
    memmove(chars, chars + columns, size - columns);
    memset(chars + size - columns, ' ', columns);
    memmove(attrs, attrs + columns, size - columns);
    memset(attrs + size - columns, attribute, columns);
}

uint8_t video_memory_get_character(uint16_t address)
{
    return address < video_memory_size() ? active_chars()[address] : 0u;
}

void video_memory_set_character(uint16_t address, uint8_t character)
{
    if (address < video_memory_size()) active_chars()[address] = character;
}

uint8_t video_memory_get_attribute(uint16_t address)
{
    return address < video_memory_size() ? active_attrs()[address] : 0u;
}

void video_memory_set_attribute(uint16_t address, uint8_t attribute)
{
    if (address < video_memory_size()) active_attrs()[address] = attribute;
}

#ifndef PICOVGA_RP2040
uint8_t *video_memory_text80_character_row(uint8_t row)
{
    return text80_chars + (uint16_t)row * TEXT80_COLUMNS;
}
uint8_t *video_memory_text80_attribute_row(uint8_t row)
{
    return text80_attrs + (uint16_t)row * TEXT80_COLUMNS;
}
#endif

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
