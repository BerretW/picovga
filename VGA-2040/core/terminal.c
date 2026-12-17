#include "terminal.h"

#include <string.h>

#include "registers.h"
#include "sprites.h"
#include "video_memory.h"
#include "../config/video_config.h"

static uint8_t current_attribute(void)
{
    return (uint8_t)((registers_get_color() & 0x77u) |
                     ((registers_get_control() & CTRL_REVERSE_VIDEO) ?
                      0x08u : 0u));
}

static void set_foreground_color(uint8_t foreground)
{
    uint8_t color = registers_get_color();
    registers_set_color((uint8_t)((color & 0x70u) | (foreground & 0x07u)));
}

static void set_background_color(uint8_t background)
{
    uint8_t color = registers_get_color();
    registers_set_color((uint8_t)((color & 0x07u) |
                                  ((background & 0x07u) << 4)));
}

void terminal_clear_screen(void)
{
    registers_clear_screen();
}

void terminal_scroll(void)
{
    video_memory_scroll(registers_get_color() & 0x77u);
    registers_sync_vram();
}

void terminal_putchar(uint8_t character)
{
    if (graphics_receive_byte(character)) return;

    uint8_t cursor_x = registers_get_cursor_x();
    uint8_t cursor_y = registers_get_cursor_y();
    uint8_t control = registers_get_control();

    switch (character) {
        case PETSCII_CR:
            cursor_x = 0;
            if (control & CTRL_AUTO_LINE_FEED) {
                if (++cursor_y >= TEXT_ROWS) {
                    cursor_y = TEXT_ROWS - 1u;
                    terminal_scroll();
                }
            }
            registers_set_cursor(cursor_x, cursor_y);
            return;
        case PETSCII_LF:
            if (++cursor_y >= TEXT_ROWS) {
                cursor_y = TEXT_ROWS - 1u;
                terminal_scroll();
            }
            registers_set_cursor(cursor_x, cursor_y);
            return;
        case PETSCII_BACKSPACE:
        case PETSCII_DELETE:
            if (cursor_x > 0u) {
                cursor_x--;
            } else if (cursor_y > 0u) {
                cursor_y--;
                cursor_x = TEXT_COLUMNS - 1u;
            }
            video_memory_set_character((uint16_t)cursor_y * TEXT_COLUMNS + cursor_x, ' ');
            video_memory_set_attribute((uint16_t)cursor_y * TEXT_COLUMNS + cursor_x,
                                       registers_get_color() & 0x77u);
            registers_set_cursor(cursor_x, cursor_y);
            registers_sync_vram();
            return;
        case PETSCII_FORM_FEED:
        case PETSCII_CLEAR:
            terminal_clear_screen();
            return;
        case PETSCII_HOME:
            registers_set_cursor(0, 0);
            return;
        case PETSCII_CURSOR_DOWN:
            if (++cursor_y >= TEXT_ROWS) {
                cursor_y = TEXT_ROWS - 1u;
                terminal_scroll();
            }
            registers_set_cursor(cursor_x, cursor_y);
            return;
        case PETSCII_CURSOR_UP:
            if (cursor_y > 0u) cursor_y--;
            registers_set_cursor(cursor_x, cursor_y);
            return;
        case PETSCII_CURSOR_RIGHT:
            if (++cursor_x >= TEXT_COLUMNS) {
                cursor_x = 0;
                if (++cursor_y >= TEXT_ROWS) {
                    cursor_y = TEXT_ROWS - 1u;
                    terminal_scroll();
                }
            }
            registers_set_cursor(cursor_x, cursor_y);
            return;
        case PETSCII_CURSOR_LEFT:
            if (cursor_x > 0u) {
                cursor_x--;
            } else if (cursor_y > 0u) {
                cursor_y--;
                cursor_x = TEXT_COLUMNS - 1u;
            }
            registers_set_cursor(cursor_x, cursor_y);
            return;
        case PETSCII_REVERSE_ON:
            registers_set_control(control | CTRL_REVERSE_VIDEO);
            return;
        case PETSCII_REVERSE_OFF:
            registers_set_control(control & ~CTRL_REVERSE_VIDEO);
            return;
        case 0x90u: set_foreground_color(0); return;
        case 0x1Cu: set_foreground_color(1); return;
        case 0x1Eu: set_foreground_color(2); return;
        case 0x9Eu: set_foreground_color(3); return;
        case 0x1Fu: set_foreground_color(4); return;
        case 0x9Cu: set_foreground_color(5); return;
        case 0x9Fu: set_foreground_color(6); return;
        case 0x05u: set_foreground_color(7); return;
        case 0x80u: case 0x81u: case 0x82u: case 0x83u:
        case 0x84u: case 0x85u: case 0x86u: case 0x87u:
            set_background_color(character & 0x07u);
            return;
    }

    if (character < 0x20u || (character >= 0x80u && character < 0xA0u)) {
        return;
    }

    uint16_t position = (uint16_t)cursor_y * TEXT_COLUMNS + cursor_x;
    video_memory_set_character(position, character);
    video_memory_set_attribute(position, current_attribute());
    if (position == registers_get_vram_address()) {
        registers_sync_vram();
    }

    if (++cursor_x >= TEXT_COLUMNS) {
        cursor_x = 0;
        if (++cursor_y >= TEXT_ROWS) {
            cursor_y = TEXT_ROWS - 1u;
            terminal_scroll();
        }
    }
    registers_set_cursor(cursor_x, cursor_y);
}

void terminal_puts(const char *text)
{
    while (*text) {
        terminal_putchar((uint8_t)*text++);
    }
}
