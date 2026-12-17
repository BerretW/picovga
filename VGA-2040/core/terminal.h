#ifndef PICOVGA_CORE_TERMINAL_H
#define PICOVGA_CORE_TERMINAL_H

#include <stdint.h>

#define CTRL_CURSOR_ENABLE (1u << 0)
#define CTRL_REVERSE_VIDEO (1u << 1)
#define CTRL_AUTO_LINE_FEED (1u << 2)

#define PETSCII_CR 0x0Du
#define PETSCII_LF 0x0Au
#define PETSCII_BACKSPACE 0x08u
#define PETSCII_DELETE 0x14u
#define PETSCII_FORM_FEED 0x0Cu
#define PETSCII_CLEAR 0x93u
#define PETSCII_HOME 0x13u
#define PETSCII_CURSOR_DOWN 0x11u
#define PETSCII_CURSOR_UP 0x91u
#define PETSCII_CURSOR_RIGHT 0x1Du
#define PETSCII_CURSOR_LEFT 0x9Du
#define PETSCII_REVERSE_ON 0x12u
#define PETSCII_REVERSE_OFF 0x92u

/** Write one character or control code through the terminal state machine. */
void terminal_putchar(uint8_t character);
void terminal_puts(const char *text);
void terminal_clear_screen(void);
void terminal_scroll(void);

#endif
