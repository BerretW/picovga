#include "vga.h"

#include "../config/board_config.h"
#include "../config/video_config.h"
#include "../core/registers.h"
#include "../graphics/renderer.h"
#include "../graphics/vga_pixels.h"
#include "status_led.h"

#include "hardware/dma.h"
#include "hardware/pio.h"

#include "vga.pio.h"

_Static_assert(VGA_PIXELS_PER_WORD == 3u && LOGICAL_WIDTH % 3u == 2u,
               "RGB PIO padding requires two pixels in the final word");

#ifdef PICOVGA_RENDER_PROFILE_PIN
_Static_assert(PICOVGA_RENDER_PROFILE_PIN >= 0 &&
               PICOVGA_RENDER_PROFILE_PIN <= 47 &&
               (PICOVGA_RENDER_PROFILE_PIN <= 7 ||
                PICOVGA_RENDER_PROFILE_PIN >= 43),
               "Profiling GPIO is outside the valid range or already used");
#endif

static uint32_t rendered_line[LINE_BUFFER_WORDS];
static uint32_t line_buffers[LINE_BUFFER_COUNT][VGA_LINE_WORDS];

static void render_line(uint16_t line, uint32_t *buffer)
{
    renderer_render_scanline(line, rendered_line);
    vga_expand_scanline(rendered_line, buffer);
}

void vga_core1_main(void)
{
#ifdef PICOVGA_RENDER_PROFILE_PIN
    gpio_init(PICOVGA_RENDER_PROFILE_PIN);
    gpio_put(PICOVGA_RENDER_PROFILE_PIN, false);
    gpio_set_dir(PICOVGA_RENDER_PROFILE_PIN, GPIO_OUT);
#endif
    PIO hsync_pio = PIO_VGA_BLOCK;
    PIO vsync_pio = PIO_VSYNC_BLOCK;

    if (pio_set_gpio_base(hsync_pio, VGA_PIO_GPIO_BASE) != PICO_OK ||
        pio_set_gpio_base(vsync_pio, VGA_PIO_GPIO_BASE) != PICO_OK) {
        panic("Failed to set VGA PIO GPIO base");
    }

    int hsync_offset =
        pio_add_program(hsync_pio, &vga_hsync_program);
    int vsync_offset =
        pio_add_program(vsync_pio, &vga_vsync_program);
    int rgb_offset =
        pio_add_program(hsync_pio, &vga_rgb_program);
    pio_gpio_init(hsync_pio, PIN_VGA_HSYNC);
    pio_gpio_init(vsync_pio, PIN_VGA_VSYNC);
    for (uint pin = PIN_VGA_RED; pin <= PIN_VGA_LAST_COLOR; pin++) {
        pio_gpio_init(hsync_pio, pin);
    }

    pio_sm_config hsync_config =
        vga_hsync_program_get_default_config(hsync_offset);
    sm_config_set_set_pins(&hsync_config, PIN_VGA_HSYNC, 1);
    sm_config_set_clkdiv(&hsync_config,
                         (float)(SYSTEM_CLOCK_KHZ * 1000u) / VGA_PIXEL_CLOCK_HZ);
    pio_sm_set_consecutive_pindirs(hsync_pio, SM_VGA_HSYNC,
                                   PIN_VGA_HSYNC, 1, true);
    pio_sm_init(hsync_pio, SM_VGA_HSYNC,
                hsync_offset, &hsync_config);

    pio_sm_config vsync_config =
        vga_vsync_program_get_default_config(vsync_offset);
    sm_config_set_set_pins(&vsync_config, PIN_VGA_VSYNC, 1);
    sm_config_set_clkdiv(&vsync_config,
                         (float)(SYSTEM_CLOCK_KHZ * 1000u) / VGA_PIXEL_CLOCK_HZ);
    pio_sm_set_consecutive_pindirs(vsync_pio, SM_VGA_VSYNC,
                                   PIN_VGA_VSYNC, 1, true);
    pio_sm_init(vsync_pio, SM_VGA_VSYNC,
                vsync_offset, &vsync_config);

    pio_sm_config rgb_config =
        vga_rgb_program_get_default_config(rgb_offset);
    sm_config_set_out_pins(&rgb_config, PIN_VGA_RED, 9);
    sm_config_set_out_shift(&rgb_config, true, true, 27);
    sm_config_set_fifo_join(&rgb_config, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&rgb_config,
                         (float)(SYSTEM_CLOCK_KHZ * 1000u) / VGA_PIXEL_CLOCK_HZ);
    pio_sm_set_consecutive_pindirs(hsync_pio, SM_VGA_RGB,
                                   PIN_VGA_RED, 9, true);
    pio_sm_init(hsync_pio, SM_VGA_RGB, rgb_offset, &rgb_config);

    pio_sm_put_blocking(vsync_pio, SM_VGA_VSYNC,
                        VGA_HEIGHT - 1u);
    pio_sm_put_blocking(hsync_pio, SM_VGA_RGB,
                        LOGICAL_WIDTH - 1u);

    int dma_channel = dma_claim_unused_channel(true);
    dma_channel_config dma_config =
        dma_channel_get_default_config(dma_channel);
    channel_config_set_transfer_data_size(&dma_config, DMA_SIZE_32);
    channel_config_set_read_increment(&dma_config, true);
    channel_config_set_write_increment(&dma_config, false);
    channel_config_set_dreq(&dma_config,
                            pio_get_dreq(hsync_pio, SM_VGA_RGB, true));
    dma_channel_configure(dma_channel, &dma_config,
                          &hsync_pio->txf[SM_VGA_RGB],
                          line_buffers[0], VGA_LINE_WORDS, false);

    render_line(0, line_buffers[0]);
    dma_channel_start(dma_channel);
    pio_sm_set_pins_with_mask64(hsync_pio, SM_VGA_HSYNC,
                                1ull << PIN_VGA_HSYNC,
                                1ull << PIN_VGA_HSYNC);
    pio_sm_set_enabled(vsync_pio, SM_VGA_VSYNC, true);
    pio_enable_sm_mask_in_sync(hsync_pio,
                               (1u << SM_VGA_HSYNC) |
                               (1u << SM_VGA_RGB));

    uint16_t next_line = 1;
    uint8_t buffer_index = 1;

    while (true) {
        registers_set_frame_status(next_line);
#ifdef PICOVGA_RENDER_PROFILE_PIN
        gpio_put(PICOVGA_RENDER_PROFILE_PIN, true);
#endif
        render_line(next_line, line_buffers[buffer_index]);
#ifdef PICOVGA_RENDER_PROFILE_PIN
        gpio_put(PICOVGA_RENDER_PROFILE_PIN, false);
#endif
        dma_channel_wait_for_finish_blocking(dma_channel);
        dma_channel_set_read_addr(dma_channel,
                                   line_buffers[buffer_index], true);

        buffer_index ^= 1;
        if (++next_line >= VGA_TOTAL_LINES) {
            next_line = 0;
            registers_increment_frame_count();
            status_led_update(registers_get_frame_count());
        }
    }
}
