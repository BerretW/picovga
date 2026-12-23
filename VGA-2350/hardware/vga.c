#include "vga.h"

#include "../config/board_config.h"
#include "../config/video_config.h"
#include "../core/registers.h"
#include "../core/text_palette.h"
#include "../graphics/renderer.h"
#include "../graphics/vga_pixels.h"
#include "status_led.h"

#include "hardware/dma.h"
#include "hardware/pio.h"
#include "pico/time.h"

#include "vga.pio.h"
#include <string.h>

#if defined(PICOVGA_PGA2350) && !defined(PICOVGA_AV_TEST)
#define LAYER_SCANOUT
enum { lines_per_dma = 2 };
#else
enum { lines_per_dma = 1 };
#endif

_Static_assert(PIN_VGA_GREEN == PIN_VGA_RED + 3 &&
               PIN_VGA_BLUE == PIN_VGA_GREEN + 3 &&
               PIN_VGA_LAST_COLOR == PIN_VGA_BLUE + 2,
               "VGA requires three contiguous GPIOs per color");

_Static_assert(VGA_PIXELS_PER_WORD == 3u && LOGICAL_WIDTH % 3u == 2u,
               "RGB PIO padding requires two pixels in the final word");

#ifdef PICOVGA_RENDER_PROFILE_PIN
_Static_assert(PICOVGA_RENDER_PROFILE_PIN >= 0 &&
               PICOVGA_RENDER_PROFILE_PIN <= 47 &&
               PROFILE_PIN_AVAILABLE(PICOVGA_RENDER_PROFILE_PIN),
               "Profiling GPIO is outside the valid range or already used");
#endif

#ifdef PICOVGA_AV_TEST
static uint32_t palette[VGA_PALETTE_ROWS + 1][VGA_LINE_WORDS];

static uint32_t *prepare_line(uint16_t line, uint8_t index)
{
    (void)index;
    return palette[line < VGA_HEIGHT ? line / (VGA_HEIGHT / VGA_PALETTE_ROWS) : VGA_PALETTE_ROWS];
}
#else
static RenderLine rendered_line;
#ifdef PICOVGA_PGA2350
static uint16_t frame_colors[PALETTE_COLORS];
static uint8_t coverage[LOGICAL_WIDTH];
static uint32_t line_buffers[LINE_BUFFER_COUNT][2*(1+(VGA_WIDTH+2)/3)];
static unsigned prepared_words;
#else
static uint32_t line_buffers[LINE_BUFFER_COUNT][lines_per_dma * VGA_LINE_WORDS];
#endif

static uint32_t *prepare_line(uint16_t line, uint8_t index)
{
#ifdef PICOVGA_PGA2350
    if (line == 0) renderer_begin_frame(frame_colors);
    LayerView view=renderer_view();
    bool hi=view.mode==LAYER_RGB332;
    unsigned stride=1+(hi ? (VGA_WIDTH+2)/3 : VGA_LINE_WORDS);
    uint32_t *a=line_buffers[index], *b=a+stride;
    a[0]=hi ? (2048u+639u) : 319u;
    prepared_words=stride*(line==VGA_TOTAL_LINES-1 ? 1 : 2);
    if (line >= VGA_HEIGHT) {
        memset(a+1,0,(stride-1)*sizeof(*a));
    } else if (view.mode) {
        renderer_layers(line,rendered_line,coverage);
        uint16_t backdrop=frame_colors[renderer_backdrop()];
        if (hi) {
            uint8_t bitmap_rows[2 * 640];
            layers_copy_bitmap_rows(line, true, bitmap_rows);
            b[0]=a[0];
            layers_pack_hires_pair(&view,line,(uint8_t *)rendered_line,coverage,
                                   bitmap_rows,frame_colors,backdrop,a+1,b+1);
            return a;
        }
        uint8_t bitmap_row[320 * sizeof(uint16_t)];
        layers_copy_bitmap_rows(line, false, bitmap_row);
        layers_pack_lowres(&view,line,(uint8_t *)rendered_line,coverage,bitmap_row,
                           frame_colors,backdrop,a+1);
    } else {
        renderer_render_scanline(line, rendered_line);
        vga_pack_indices((const uint8_t *)rendered_line, frame_colors, a+1);
    }
    memcpy(b,a,stride*sizeof(*a));
    // Only the first back-porch line waits for the end of physical VSYNC.
    // A missed line deadline cannot shift the origin of subsequent frames.
    if (line == VGA_HEIGHT + VGA_FRONT_PORCH_LINES + VGA_SYNC_LINES)
        a[0] |= 1024u;
#else
    renderer_render_scanline(line, rendered_line);
    vga_expand_scanline(rendered_line, line_buffers[index]);
#endif
    return line_buffers[index];
}
#endif

void vga_core1_main(void)
{
#ifdef PICOVGA_AV_TEST
    for (uint row = 0; row < VGA_PALETTE_ROWS; ++row) {
        vga_palette_row(row, palette[row]);
    }
#endif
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
#ifdef LAYER_SCANOUT
    int rgb_offset=pio_add_program(hsync_pio,&vga_rgb_layers_program);
#else
    int rgb_offset=pio_add_program(hsync_pio,&vga_rgb_program);
#endif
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

#ifdef LAYER_SCANOUT
    pio_sm_config rgb_config=vga_rgb_layers_program_get_default_config(rgb_offset);
#else
    pio_sm_config rgb_config=vga_rgb_program_get_default_config(rgb_offset);
#endif
    sm_config_set_out_pins(&rgb_config, PIN_VGA_RED, 9);
    sm_config_set_out_shift(&rgb_config, true, true, 27);
    sm_config_set_fifo_join(&rgb_config, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&rgb_config,
                         (float)(SYSTEM_CLOCK_KHZ * 1000u) / VGA_PIXEL_CLOCK_HZ);
#ifdef LAYER_SCANOUT
    sm_config_set_clkdiv(&rgb_config,(float)(SYSTEM_CLOCK_KHZ*1000u)/(2*VGA_PIXEL_CLOCK_HZ));
#endif
    pio_sm_set_consecutive_pindirs(hsync_pio, SM_VGA_RGB,
                                   PIN_VGA_RED, 9, true);
    pio_sm_init(hsync_pio, SM_VGA_RGB, rgb_offset, &rgb_config);

    pio_sm_put_blocking(vsync_pio, SM_VGA_VSYNC,
                        VGA_HEIGHT - 1u);
#ifndef LAYER_SCANOUT
    pio_sm_put_blocking(hsync_pio, SM_VGA_RGB,
                        LOGICAL_WIDTH - 1u);
#endif

    int dma_channel = dma_claim_unused_channel(true);
    dma_channel_config dma_config =
        dma_channel_get_default_config(dma_channel);
    channel_config_set_transfer_data_size(&dma_config, DMA_SIZE_32);
    channel_config_set_read_increment(&dma_config, true);
    channel_config_set_write_increment(&dma_config, false);
    channel_config_set_dreq(&dma_config,
                            pio_get_dreq(hsync_pio, SM_VGA_RGB, true));
    uint32_t *first=prepare_line(0,0);
    dma_channel_configure(dma_channel, &dma_config,
                          &hsync_pio->txf[SM_VGA_RGB],
                          first,
#ifdef LAYER_SCANOUT
                          prepared_words,
#else
                          lines_per_dma * VGA_LINE_WORDS,
#endif
                          false);

    dma_channel_start(dma_channel);
    pio_sm_set_pins_with_mask64(hsync_pio, SM_VGA_HSYNC,
                                1ull << PIN_VGA_HSYNC,
                                1ull << PIN_VGA_HSYNC);
    pio_sm_set_enabled(vsync_pio, SM_VGA_VSYNC, true);
    pio_enable_sm_mask_in_sync(hsync_pio,
                               (1u << SM_VGA_HSYNC) |
                               (1u << SM_VGA_RGB));

    uint16_t next_line = lines_per_dma;
    uint8_t buffer_index = 1;
#ifdef LAYER_SCANOUT
    unsigned peak_us = 0;
#endif

    while (true) {
#ifndef PICOVGA_AV_TEST
        registers_set_frame_status(next_line);
#endif
#ifdef PICOVGA_RENDER_PROFILE_PIN
        gpio_put(PICOVGA_RENDER_PROFILE_PIN, true);
#endif
#ifdef LAYER_SCANOUT
        uint32_t start = time_us_32();
#endif
        uint32_t *next_buffer = prepare_line(next_line, buffer_index);
#ifdef LAYER_SCANOUT
        if (next_line < VGA_HEIGHT) {
            unsigned elapsed = time_us_32() - start;
            if (elapsed > peak_us) peak_us = elapsed;
        } else if (next_line == VGA_HEIGHT) {
            layers_publish_render_peak(peak_us);
            peak_us = 0;
        }
#endif
#ifdef PICOVGA_RENDER_PROFILE_PIN
        gpio_put(PICOVGA_RENDER_PROFILE_PIN, false);
#endif
        dma_channel_wait_for_finish_blocking(dma_channel);
#if defined(PICOVGA_PGA2350) && !defined(PICOVGA_AV_TEST)
        // 525 is odd: the last blank line must not spill into the next frame.
        dma_channel_set_trans_count(dma_channel, prepared_words, false);
#endif
        dma_channel_set_read_addr(dma_channel,
                                   next_buffer, true);

        buffer_index ^= 1;
        next_line += lines_per_dma;
        if (next_line >= VGA_TOTAL_LINES) {
            next_line = 0;
#ifndef PICOVGA_AV_TEST
            registers_increment_frame_count();
            status_led_update(registers_get_frame_count());
#endif
        }
    }
}
