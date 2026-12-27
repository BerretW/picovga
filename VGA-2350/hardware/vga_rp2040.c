#include "vga.h"

#include "../config/board_config.h"
#include "../config/video_config.h"
#include "../core/registers.h"
#include "../core/layers.h"
#include "../graphics/renderer.h"
#include "../graphics/vga_pixels.h"
#include "status_led.h"

#include "hardware/dma.h"
#include "hardware/pio.h"
#include "pico/time.h"

#include "vga.pio.h"
#include <string.h>

#ifdef PICOVGA_RENDER_PROFILE_PIN
_Static_assert(PICOVGA_RENDER_PROFILE_PIN >= 0 &&
               PICOVGA_RENDER_PROFILE_PIN <= 29 &&
               (PICOVGA_RENDER_PROFILE_PIN < PIN_D0 ||
                PICOVGA_RENDER_PROFILE_PIN > PIN_MEM_W) &&
               PICOVGA_RENDER_PROFILE_PIN != PIN_VGA_HSYNC &&
               PICOVGA_RENDER_PROFILE_PIN != PIN_VGA_VSYNC &&
               PICOVGA_RENDER_PROFILE_PIN != PIN_STATUS_LED &&
               (PICOVGA_RENDER_PROFILE_PIN < PIN_VGA_RED ||
                PICOVGA_RENDER_PROFILE_PIN > PIN_VGA_BLUE) &&
               PICOVGA_RENDER_PROFILE_PIN != PIN_RESET,
               "Profiling GPIO is outside the valid range or already used");
#endif

_Static_assert(PIN_VGA_HSYNC == 14 && PIN_VGA_VSYNC == 15,
               "vga_rp2040.pio waits on fixed sync GPIOs");

// Header word and 40 pixel words, sent twice per logical line.
enum { LINE_STRIDE = 1 + LINE_BUFFER_WORDS, LINE_HEADER = LOGICAL_WIDTH - 1,
       LINE_ANCHOR = 1 << 10 };

static RenderLine rendered_line;
static uint16_t frame_colors[PALETTE_COLORS];
static uint8_t coverage[LOGICAL_WIDTH];
static uint32_t line_buffers[LINE_BUFFER_COUNT][2 * LINE_STRIDE];
static unsigned prepared_words;

static uint32_t *prepare_line(uint16_t line, uint8_t index)
{
    if (line == 0) renderer_begin_frame(frame_colors);
    LayerView view = renderer_view();
    uint32_t *a = line_buffers[index];
    a[0] = LINE_HEADER;
    prepared_words = line == VGA_TOTAL_LINES - 1 ? LINE_STRIDE : 2 * LINE_STRIDE;
    if (line >= VGA_HEIGHT) {
        memset(a + 1, 0, LINE_BUFFER_WORDS * sizeof(*a));
    } else if (view.mode) {
        renderer_layers(line, rendered_line, coverage);
        layers_pack_lowres(&view, line, (const uint8_t *)rendered_line, coverage,
                           frame_colors, frame_colors[renderer_backdrop()], a + 1);
    } else {
        renderer_render_scanline(line, rendered_line);
        vga_pack_indices((const uint8_t *)rendered_line, frame_colors, a + 1);
    }
    memcpy(a + LINE_STRIDE, a, LINE_STRIDE * sizeof(*a));
    // Only the first back-porch line waits for the end of physical VSYNC.
    if (line == VGA_HEIGHT + VGA_FRONT_PORCH_LINES + VGA_SYNC_LINES)
        a[0] |= LINE_ANCHOR;
    return a;
}

static void panic_if_program_failed(int hsync_offset, int vsync_offset,
                                    int rgb_offset)
{
    if (hsync_offset < 0 || vsync_offset < 0 || rgb_offset < 0) {
        panic("Failed to load VGA PIO programs");
    }
}

void vga_core1_main(void)
{
#ifdef PICOVGA_RENDER_PROFILE_PIN
    gpio_init(PICOVGA_RENDER_PROFILE_PIN);
    gpio_put(PICOVGA_RENDER_PROFILE_PIN, false);
    gpio_set_dir(PICOVGA_RENDER_PROFILE_PIN, GPIO_OUT);
#endif
    PIO hsync_pio = PIO_VGA_BLOCK;
    PIO vsync_pio = PIO_BUS_WRITE_BLOCK;

    int hsync_offset =
        pio_add_program(hsync_pio, &vga_hsync_program);
    int vsync_offset =
        pio_add_program(vsync_pio, &vga_vsync_program);
    int rgb_offset =
        pio_add_program(hsync_pio, &vga_rgb_program);
    panic_if_program_failed(hsync_offset, vsync_offset, rgb_offset);

    pio_gpio_init(hsync_pio, PIN_VGA_HSYNC);
    pio_gpio_init(vsync_pio, PIN_VGA_VSYNC);
    for (uint pin = PIN_VGA_RED; pin <= PIN_VGA_BLUE; pin++) {
        pio_gpio_init(hsync_pio, pin);
    }

    pio_sm_config hsync_config =
        vga_hsync_program_get_default_config(hsync_offset);
    sm_config_set_set_pins(&hsync_config, PIN_VGA_HSYNC, 1);
    sm_config_set_clkdiv(&hsync_config, 10.0f);
    pio_sm_set_consecutive_pindirs(hsync_pio, SM_VGA_HSYNC,
                                   PIN_VGA_HSYNC, 1, true);
    pio_sm_init(hsync_pio, SM_VGA_HSYNC,
                hsync_offset, &hsync_config);

    pio_sm_config vsync_config =
        vga_vsync_program_get_default_config(vsync_offset);
    sm_config_set_set_pins(&vsync_config, PIN_VGA_VSYNC, 1);
    sm_config_set_clkdiv(&vsync_config, 10.0f);
    pio_sm_set_consecutive_pindirs(vsync_pio, SM_VGA_VSYNC,
                                   PIN_VGA_VSYNC, 1, true);
    pio_sm_init(vsync_pio, SM_VGA_VSYNC,
                vsync_offset, &vsync_config);

    pio_sm_config rgb_config =
        vga_rgb_program_get_default_config(rgb_offset);
    sm_config_set_out_pins(&rgb_config, PIN_VGA_RED, 3);
    sm_config_set_out_shift(&rgb_config, true, true, 24);
    sm_config_set_fifo_join(&rgb_config, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&rgb_config, 10.0f);
    pio_sm_set_consecutive_pindirs(hsync_pio, SM_VGA_RGB,
                                   PIN_VGA_RED, 3, true);
    pio_sm_init(hsync_pio, SM_VGA_RGB, rgb_offset, &rgb_config);

    pio_sm_put_blocking(vsync_pio, SM_VGA_VSYNC,
                        VGA_HEIGHT - 1u);

    int dma_channel = dma_claim_unused_channel(true);
    dma_channel_config dma_config =
        dma_channel_get_default_config(dma_channel);
    channel_config_set_transfer_data_size(&dma_config, DMA_SIZE_32);
    channel_config_set_read_increment(&dma_config, true);
    channel_config_set_write_increment(&dma_config, false);
    channel_config_set_dreq(&dma_config,
                            pio_get_dreq(hsync_pio, SM_VGA_RGB, true));
    uint32_t *first = prepare_line(0, 0);
    dma_channel_configure(dma_channel, &dma_config,
                          &hsync_pio->txf[SM_VGA_RGB],
                          first, prepared_words, false);

    dma_channel_start(dma_channel);
    pio_sm_set_pins_with_mask(hsync_pio, SM_VGA_HSYNC,
                              1u << PIN_VGA_HSYNC,
                              1u << PIN_VGA_HSYNC);
    pio_sm_set_enabled(vsync_pio, SM_VGA_VSYNC, true);
    pio_enable_sm_mask_in_sync(hsync_pio,
                               (1u << SM_VGA_HSYNC) |
                               (1u << SM_VGA_RGB));

    uint16_t next_line = 2;
    uint8_t buffer_index = 1;
    unsigned peak_us = 0;

    while (true) {
        registers_set_frame_status(next_line);
#ifdef PICOVGA_RENDER_PROFILE_PIN
        gpio_put(PICOVGA_RENDER_PROFILE_PIN, true);
#endif
        uint32_t start = time_us_32();
        uint32_t *next_buffer = prepare_line(next_line, buffer_index);
        if (next_line < VGA_HEIGHT) {
            unsigned elapsed = time_us_32() - start;
            if (elapsed > peak_us) peak_us = elapsed;
        } else if (next_line == VGA_HEIGHT) {
            layers_publish_render_peak(peak_us);
            peak_us = 0;
        }
#ifdef PICOVGA_RENDER_PROFILE_PIN
        gpio_put(PICOVGA_RENDER_PROFILE_PIN, false);
#endif
        dma_channel_wait_for_finish_blocking(dma_channel);
        dma_channel_set_trans_count(dma_channel, prepared_words, false);
        dma_channel_set_read_addr(dma_channel, next_buffer, true);

        buffer_index ^= 1;
        next_line += 2;
        if (next_line >= VGA_TOTAL_LINES) {
            next_line = 0;
            registers_increment_frame_count();
            status_led_update(registers_get_frame_count());
        }
    }
}
