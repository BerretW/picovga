#include "pico/multicore.h"
#include "config/board_config.h"

#include "hardware/board.h"
#include "hardware/bus.h"
#include "hardware/status_led.h"
#include "hardware/vga.h"
#include "core/registers.h"
#include "core/sprites.h"
#include "core/terminal.h"
#include "core/video_memory.h"

int main(void)
{
    board_init();

    registers_init();
    video_memory_clear(registers_get_color() & 0x77u);
    terminal_clear_screen();

    terminal_puts("\x9F\xF6\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF7");
    terminal_puts("\xF5   \x9E*** \x05COMMODORE PET VGA 40X25 \x9E***    \x9F\xF5");
    terminal_puts("\xF8\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF9");
    terminal_puts("\x1E" BOARD_NAME " / VGA TEST.\r\r");
#ifdef PICOVGA_256_SPRITES
    terminal_puts("256 SPRITES / EXPERIMENT.\r");
#endif
#ifdef PICOVGA_IGNORE_BUS_RESET
    terminal_puts("BUS RESET IGNORED.\r");
#endif
#ifdef PICOVGA_READ_DIAGNOSTIC
    terminal_puts("READ DIAGNOSTIC: FIXED 5.\r");
#elif defined(PICOVGA_DMA_DIAGNOSTIC)
    terminal_puts("READ DIAGNOSTIC: DMA.\r");
#else
    terminal_puts("65C02 READ / WRITE TEST.\r");
#endif

    registers_sync_vram();
    registers_sync_cursor();
    sprites_reset();
    bus_init();
    status_led_init();
    multicore_launch_core1(vga_core1_main);
    bus_core0_loop();
}
