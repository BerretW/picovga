#include "text_palette.h"
#include "../graphics/vga_pixels.h"
#include <string.h>

#if PICO_ON_DEVICE
#include "pico/critical_section.h"
static critical_section_t lock;
static void enter(void) { critical_section_enter_blocking(&lock); }
static void leave(void) { critical_section_exit(&lock); }
#else
static void enter(void) {}
static void leave(void) {}
#endif

static uint16_t palettes[16][TEXT_PALETTE_SIZE];
static uint8_t selected;

void text_palette_reset(void)
{
    uint16_t defaults[TEXT_PALETTE_SIZE];
    for (unsigned int i = 0; i < 8; ++i) {
        defaults[i] = vga_dac_color(i & 1 ? 7 : 0, i & 2 ? 7 : 0, i & 4 ? 7 : 0);
        defaults[i + 8] = vga_dac_color(i, i, i);
    }
    enter();
    for (unsigned int i = 0; i < 16; ++i) memcpy(palettes[i], defaults, sizeof(defaults));
    selected = 0;
    leave();
}

void text_palette_init(void)
{
#if PICO_ON_DEVICE
    critical_section_init(&lock);
#endif
    text_palette_reset();
}

void text_palette_select(uint8_t id)
{
    if (id >= 16) return;
    enter();
    selected = id;
    leave();
}

void text_palette_define(uint8_t id, uint8_t entry, uint8_t lo, uint8_t hi)
{
    if (id >= 16 || entry >= TEXT_PALETTE_SIZE || (lo & 0x88u) || hi > 7) return;
    uint16_t rgb = vga_dac_color(hi, lo >> 4, lo & 7u);
    enter();
    palettes[id][entry] = rgb;
    leave();
}

uint8_t text_palette_snapshot(uint16_t colors[PALETTE_COLORS])
{
    enter();
    memcpy(colors, palettes, sizeof(palettes));
    uint8_t id = selected;
    leave();
    return id;
}
