#include <string.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "hardware/pwm.h"
#include "hardware/vreg.h"

#include "vga.pio.h"
#include "bus_65c02.pio.h"
#include "font8x8.h"

// --- Pinout pro RP2040-Zero ---
#define PIN_D0      0   // GP0..GP7 (obousmerna datova sbernice pres 74LVC4245A)
#define PIN_A0      8   // GP8..GP10 (A0..A2 = 8 registru)
#define PIN_MEM_R   11  // /MEM_R (LV_R z pinu 25 prevodniku, drive A3)
#define PIN_CS      12  // /CS (/DEV_2)
#define PIN_MEM_W   13  // /MEM_W
#define PIN_RESET   29  // /RESET

#define PIN_HSYNC   14
#define PIN_VSYNC   15
#define PIN_RGB     26  // GP26=R, GP27=G, GP28=B
#define PIN_STATUS_LED PICO_DEFAULT_WS2812_PIN

#define SM_VGA_HSYNC 0
#define SM_BUS_READ  1  // PIO0 SM1
#define SM_VGA_RGB   2
#define SM_BUS_WRITE 0  // PIO1 SM0
#define SM_VGA_VSYNC 1

// --- Parametry obrazovky 40x25 ---
#define COLS        40
#define ROWS        25
#define VRAM_SIZE   (COLS * ROWS)
#define VGA_LINES   525
#define SPRITE_COUNT 4
#define SPRITE_SIZE  16
#define SPRITE_MONO_BYTES (SPRITE_SIZE * SPRITE_SIZE / 8)
#define SPRITE_COLOR_BYTES (SPRITE_SIZE * SPRITE_SIZE / 2)
#define SPRITE_X_MASK 0x1FFu
#define SPRITE_Y_SHIFT 9u
#define SPRITE_COLOR_SHIFT 17u
#define SPRITE_ENABLED (1u << 20)
#define SPRITE_BANK (1u << 21)
#define SPRITE_MULTICOLOR (1u << 22)

#define STATUS_READY  0x80u
#define STATUS_VBLANK 0x01u

_Static_assert(sizeof(vga_hsync_program_instructions) / sizeof(uint16_t) +
               sizeof(vga_rgb_program_instructions) / sizeof(uint16_t) +
               sizeof(bus_read_program_instructions) / sizeof(uint16_t) <= PIO_INSTRUCTION_COUNT,
               "VGA and bus_read PIO0 programs exceed instruction memory");
_Static_assert(sizeof(vga_vsync_program_instructions) / sizeof(uint16_t) +
               sizeof(bus_write_program_instructions) / sizeof(uint16_t) <= PIO_INSTRUCTION_COUNT,
               "VGA and bus_write PIO1 programs exceed instruction memory");

static uint8_t vram[VRAM_SIZE];
static uint8_t cram[VRAM_SIZE];             // Barva kazdeho znaku: b0..2=FG, b3=RVS, b4..6=BG
static volatile uint8_t cur_x = 0;
static volatile uint8_t cur_y = 0;
static volatile uint8_t color_reg = 0x02;   // Aktualni pero/pozadi: Zelena (2) na cerne (0)
static volatile uint8_t ctrl_reg  = 0x05;   // Bit0=kurzor, Bit1=inverze, Bit2=auto-LF
static volatile uint16_t vram_ptr = 0;
static volatile bool vram_sel_color = false; // Bit 7 registru 2: 0=VRAM, 1=CRAM
static volatile uint32_t frame_cnt = 0;
static volatile uint32_t sprite_config[SPRITE_COUNT];
static volatile uint8_t sprite_bitmap[SPRITE_COUNT][2][SPRITE_COLOR_BYTES];

typedef enum {
    SPRITE_RX_IDLE,
    SPRITE_RX_OPCODE,
    SPRITE_RX_PAYLOAD
} sprite_rx_state_t;

static sprite_rx_state_t sprite_rx_state = SPRITE_RX_IDLE;
static uint8_t sprite_rx_opcode;
static uint8_t sprite_rx_size;
static uint8_t sprite_rx_offset;
static uint8_t sprite_rx_data[SPRITE_COLOR_BYTES + 5];

// Predpripravene odpovedi pro hardwarove DMA cteni z 65C02: 0x0000FFdd
// Zarovnani na 32 B umoznuje PIO primo skladat 32-bit adresu &read_regs[A0..A2].
static volatile uint32_t __attribute__((aligned(32))) read_regs[8] = {
    0xFF00u | STATUS_READY,
    0xFF00u,
    0xFF00u,
    0xFF00u | ' ',
    0xFF00u,
    0xFF00u,
    0xFF00u | 0x02u,
    0xFF00u | 0x05u
};

static int dma_rd_addr = -1;
static int dma_rd_data = -1;
static int dma_led = -1;
static uint32_t led_frames[2][25];

static void status_led_init(void) {
    uint slice = pwm_gpio_to_slice_num(PIN_STATUS_LED);
    uint channel = pwm_gpio_to_channel(PIN_STATUS_LED);
    uint32_t period = clock_get_hz(clk_sys) / 800000u;
    uint32_t zero = (period * 3u / 10u) << (channel * 16u);
    uint32_t one = (period * 6u / 10u) << (channel * 16u);

    // WS2812 uses GRB, most significant bit first; the last PWM period drives low.
    for (uint state = 0; state < 2; state++) {
        uint32_t color = state ? 0x080000u : 0u;
        for (uint bit = 0; bit < 24; bit++) {
            led_frames[state][bit] = (color & (1u << (23u - bit))) ? one : zero;
        }
        led_frames[state][24] = 0;
    }

    pwm_config pc = pwm_get_default_config();
    pwm_config_set_wrap(&pc, (uint16_t)(period - 1u));
    pwm_init(slice, &pc, false);
    pwm_set_both_levels(slice, 0, 0);
    gpio_set_function(PIN_STATUS_LED, GPIO_FUNC_PWM);
    pwm_set_enabled(slice, true);

    dma_led = dma_claim_unused_channel(true);
    dma_channel_config dc = dma_channel_get_default_config(dma_led);
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, true);
    channel_config_set_write_increment(&dc, false);
    channel_config_set_dreq(&dc, pwm_get_dreq(slice));
    dma_channel_configure(dma_led, &dc, &pwm_hw->slice[slice].cc,
                          led_frames[0], 25, false);
}

static void status_led_frame(void) {
    static int last_state = -1;
    int state = (frame_cnt >> 5) & 1u;
    if (state != last_state && !dma_channel_is_busy(dma_led)) {
        dma_channel_set_read_addr(dma_led, led_frames[state], false);
        dma_channel_set_trans_count(dma_led, 25, true);
        last_state = state;
    }
}

// Masky pro rychle vykresleni 4 pixelu (12 bitu) s libovolnou barvou FG/BG nasobenim
static const uint32_t nibble_fg_mask[16] = {
    0x000u, 0x200u, 0x040u, 0x240u,
    0x008u, 0x208u, 0x048u, 0x248u,
    0x001u, 0x201u, 0x041u, 0x241u,
    0x009u, 0x209u, 0x049u, 0x249u
};
static const uint32_t nibble_bg_mask[16] = {
    0x249u, 0x049u, 0x209u, 0x009u,
    0x241u, 0x041u, 0x201u, 0x001u,
    0x248u, 0x048u, 0x208u, 0x008u,
    0x240u, 0x040u, 0x200u, 0x000u
};

static inline uint8_t current_attr(void) {
    return (uint8_t)((color_reg & 0x77u) | ((ctrl_reg & 0x02u) ? 0x08u : 0x00u));
}

static inline void sync_vram_read_regs(void) {
    uint16_t ptr = vram_ptr;
    uint8_t hi = (uint8_t)(((ptr >> 8) & 0x03u) | (vram_sel_color ? 0x80u : 0x00u));
    uint8_t val = 0u;
    if (ptr < VRAM_SIZE) {
        val = vram_sel_color ? cram[ptr] : vram[ptr];
    }
    read_regs[1] = 0xFF00u | (ptr & 0xFFu);
    read_regs[2] = 0xFF00u | hi;
    read_regs[3] = 0xFF00u | val;
}

static inline void sync_cursor_regs(void) {
    read_regs[4] = 0xFF00u | cur_x;
    read_regs[5] = 0xFF00u | cur_y;
}

static inline void poll_vram_read_autoinc(void) {
    if (dma_rd_data >= 0 && (dma_hw->intr & (1u << dma_rd_data))) {
        dma_hw->intr = (1u << dma_rd_data);
        if (dma_hw->ch[dma_rd_data].read_addr == (uintptr_t)&read_regs[3]) {
            uint16_t ptr = vram_ptr + 1u;
            if (ptr >= VRAM_SIZE) ptr = 0u;
            vram_ptr = ptr;
            sync_vram_read_regs();
        }
    }
}

static void screen_clear(void) {
    memset(vram, ' ', VRAM_SIZE);
    memset(cram, color_reg & 0x77u, VRAM_SIZE);
    cur_x = 0;
    cur_y = 0;
    sync_cursor_regs();
    sync_vram_read_regs();
}

static void screen_scroll(void) {
    memmove(&vram[0], &vram[COLS], VRAM_SIZE - COLS);
    memset(&vram[VRAM_SIZE - COLS], ' ', COLS);
    memmove(&cram[0], &cram[COLS], VRAM_SIZE - COLS);
    memset(&cram[VRAM_SIZE - COLS], color_reg & 0x77u, COLS);
    sync_vram_read_regs();
}

static void set_fg_color(uint8_t fg) {
    color_reg = (uint8_t)((color_reg & 0x70u) | (fg & 0x07u));
    read_regs[6] = 0xFF00u | color_reg;
}

static void set_bg_color(uint8_t bg) {
    color_reg = (uint8_t)((color_reg & 0x07u) | ((bg & 0x07u) << 4));
    read_regs[6] = 0xFF00u | color_reg;
}

static void sprite_apply_packet(void) {
    uint32_t config;
    uint16_t x;
    uint8_t id = sprite_rx_data[0];
    uint8_t high_x = sprite_rx_data[2];
    uint8_t bank;
    if (id >= SPRITE_COUNT || high_x > 1u) return;
    x = (uint16_t)sprite_rx_data[1] | ((uint16_t)high_x << 8);
    if (x > 319u || sprite_rx_data[3] >= 240u) return;

    if (sprite_rx_opcode == 0x01u || sprite_rx_opcode == 0x03u) {
        uint8_t bitmap_offset = (sprite_rx_opcode == 0x01u) ? 5u : 4u;
        uint8_t bitmap_size = (sprite_rx_opcode == 0x01u) ?
                              SPRITE_MONO_BYTES : SPRITE_COLOR_BYTES;
        config = sprite_config[id];
        bank = (uint8_t)(((config & SPRITE_BANK) == 0u) ? 1u : 0u);
        for (uint16_t i = 0; i < bitmap_size; i++) {
            sprite_bitmap[id][bank][i] = sprite_rx_data[bitmap_offset + i];
        }
        config = (uint32_t)x |
                 ((uint32_t)sprite_rx_data[3] << SPRITE_Y_SHIFT) |
                 (bank ? SPRITE_BANK : 0u);
        if (sprite_rx_opcode == 0x01u) {
            config |= (uint32_t)(sprite_rx_data[4] & 0x07u) << SPRITE_COLOR_SHIFT;
            if (sprite_rx_data[5u + SPRITE_MONO_BYTES] != 0u) config |= SPRITE_ENABLED;
        } else {
            config |= SPRITE_MULTICOLOR;
            if (sprite_rx_data[4u + SPRITE_COLOR_BYTES] != 0u) config |= SPRITE_ENABLED;
        }
        sprite_config[id] = config;
    } else {
        config = sprite_config[id];
        config &= SPRITE_BANK | SPRITE_MULTICOLOR | (0x07u << SPRITE_COLOR_SHIFT);
        config |= (uint32_t)x | ((uint32_t)sprite_rx_data[3] << SPRITE_Y_SHIFT);
        if (sprite_rx_data[4] != 0u) config |= SPRITE_ENABLED;
        sprite_config[id] = config;
    }
}

static bool sprite_receive_byte(uint8_t data) {
    switch (sprite_rx_state) {
        case SPRITE_RX_IDLE:
            if (data == 0x1Bu) {
                sprite_rx_state = SPRITE_RX_OPCODE;
                return true;
            }
            return false;
        case SPRITE_RX_OPCODE:
            if (data == 0x01u) {
                sprite_rx_size = SPRITE_MONO_BYTES + 6u;
            } else if (data == 0x02u) {
                sprite_rx_size = 5u;
            } else if (data == 0x03u) {
                sprite_rx_size = SPRITE_COLOR_BYTES + 5u;
            } else {
                sprite_rx_state = SPRITE_RX_IDLE;
                return true;
            }
            sprite_rx_opcode = data;
            sprite_rx_offset = 0;
            sprite_rx_state = SPRITE_RX_PAYLOAD;
            return true;
        case SPRITE_RX_PAYLOAD:
            sprite_rx_data[sprite_rx_offset++] = data;
            if (sprite_rx_offset >= sprite_rx_size) {
                sprite_apply_packet();
                sprite_rx_state = SPRITE_RX_IDLE;
            }
            return true;
    }

    sprite_rx_state = SPRITE_RX_IDLE;
    return true;
}

static void term_putchar(uint8_t ch) {
    if (sprite_receive_byte(ch)) return;

    switch (ch) {
        case 0x0D: // CR (Enter)
            cur_x = 0;
            if (ctrl_reg & 0x04) {
                if (++cur_y >= ROWS) {
                    cur_y = ROWS - 1;
                    screen_scroll();
                }
            }
            sync_cursor_regs();
            return;
        case 0x0A: // LF
            if (++cur_y >= ROWS) {
                cur_y = ROWS - 1;
                screen_scroll();
            }
            sync_cursor_regs();
            return;
        case 0x08: // Backspace
        case 0x14: // PETSCII DEL
            if (cur_x > 0) {
                cur_x--;
            } else if (cur_y > 0) {
                cur_y--;
                cur_x = COLS - 1;
            }
            vram[cur_y * COLS + cur_x] = ' ';
            cram[cur_y * COLS + cur_x] = color_reg & 0x77u;
            sync_cursor_regs();
            sync_vram_read_regs();
            return;
        case 0x0C: // FF
        case 0x93: // PETSCII CLR
            screen_clear();
            return;
        case 0x13: // PETSCII HOME
            cur_x = 0;
            cur_y = 0;
            sync_cursor_regs();
            return;
        case 0x11: // PETSCII CURSOR DOWN
            if (++cur_y >= ROWS) {
                cur_y = ROWS - 1;
                screen_scroll();
            }
            sync_cursor_regs();
            return;
        case 0x91: // PETSCII CURSOR UP
            if (cur_y > 0) cur_y--;
            sync_cursor_regs();
            return;
        case 0x1D: // PETSCII CURSOR RIGHT
            if (++cur_x >= COLS) {
                cur_x = 0;
                if (++cur_y >= ROWS) {
                    cur_y = ROWS - 1;
                    screen_scroll();
                }
            }
            sync_cursor_regs();
            return;
        case 0x9D: // PETSCII CURSOR LEFT
            if (cur_x > 0) {
                cur_x--;
            } else if (cur_y > 0) {
                cur_y--;
                cur_x = COLS - 1;
            }
            sync_cursor_regs();
            return;
        case 0x12: // PETSCII RVS ON
            ctrl_reg |= 0x02;
            read_regs[7] = 0xFF00u | ctrl_reg;
            return;
        case 0x92: // PETSCII RVS OFF
            ctrl_reg &= ~0x02;
            read_regs[7] = 0xFF00u | ctrl_reg;
            return;

        // PETSCII barvy textu (FG)
        case 0x90: set_fg_color(0); return; // Black
        case 0x1C: set_fg_color(1); return; // Red
        case 0x1E: set_fg_color(2); return; // Green
        case 0x9E: set_fg_color(3); return; // Yellow
        case 0x1F: set_fg_color(4); return; // Blue
        case 0x9C: set_fg_color(5); return; // Magenta
        case 0x9F: set_fg_color(6); return; // Cyan
        case 0x05: set_fg_color(7); return; // White

        // Rozsirene kody 0x80..0x87: barva pozadi (BG) 0..7
        case 0x80: case 0x81: case 0x82: case 0x83:
        case 0x84: case 0x85: case 0x86: case 0x87:
            set_bg_color(ch & 0x07u);
            return;
    }

    if (ch < 0x20 || (ch >= 0x80 && ch < 0xA0)) return;

    uint16_t pos = (uint16_t)cur_y * COLS + cur_x;
    vram[pos] = ch;
    cram[pos] = current_attr();
    if (pos == vram_ptr) {
        sync_vram_read_regs();
    }

    if (++cur_x >= COLS) {
        cur_x = 0;
        if (++cur_y >= ROWS) {
            cur_y = ROWS - 1;
            screen_scroll();
        }
    }
    sync_cursor_regs();
}

static void term_puts(const char *s) {
    while (*s) term_putchar((uint8_t)*s++);
}

// --- CORE 1: VGA generator ---
static uint32_t linebuf[2][COLS];

static inline void sprite_draw_pixel(uint32_t *buf, uint16_t x, uint8_t color) {
    if (x >= 320u) return;

    uint32_t shift = (x & 0x07u) * 3u;
    uint32_t *word = &buf[x >> 3];
    *word = (*word & ~(0x07u << shift)) | ((uint32_t)color << shift);
}

static void render_sprites(uint16_t vga_line, uint32_t *buf) {
    if (vga_line >= 480u) return;

    uint16_t sprite_y = vga_line >> 1;
    for (uint8_t id = 0; id < SPRITE_COUNT; id++) {
        uint32_t config = sprite_config[id];
        if ((config & SPRITE_ENABLED) == 0u) continue;

        uint16_t x = config & SPRITE_X_MASK;
        uint16_t y = (config >> SPRITE_Y_SHIFT) & 0xFFu;
        uint16_t row = sprite_y - y;
        if (sprite_y < y || row >= SPRITE_SIZE) continue;

        uint8_t bank = (config & SPRITE_BANK) != 0u;
        if (config & SPRITE_MULTICOLOR) {
            for (uint8_t pair = 0; pair < SPRITE_SIZE / 2u; pair++) {
                uint8_t colors = sprite_bitmap[id][bank][row * (SPRITE_SIZE / 2u) + pair];
                uint8_t left_color = colors >> 4;
                uint8_t right_color = colors & 0x0Fu;
                if (left_color > 0u && left_color <= 8u) {
                    sprite_draw_pixel(buf, x + pair * 2u, left_color - 1u);
                }
                if (right_color > 0u && right_color <= 8u) {
                    sprite_draw_pixel(buf, x + pair * 2u + 1u, right_color - 1u);
                }
            }
        } else {
            uint8_t color = (config >> SPRITE_COLOR_SHIFT) & 0x07u;
            uint16_t pixels = ((uint16_t)sprite_bitmap[id][bank][row * 2u] << 8) |
                              sprite_bitmap[id][bank][row * 2u + 1u];
            for (uint8_t bit = 0; bit < SPRITE_SIZE; bit++) {
                if (pixels & (0x8000u >> bit)) {
                    sprite_draw_pixel(buf, x + bit, color);
                }
            }
        }
    }
}

static void render_scanline(uint16_t vga_line, uint32_t *buf) {
    if (vga_line >= 480) {
        memset(buf, 0, COLS * sizeof(*buf));
        render_sprites(vga_line, buf);
        return;
    }

    // 400 aktivnich radku vycentrovanych do 480 (40 radku okraj nahore/dole)
    if (vga_line < 40 || vga_line >= 440) {
        uint32_t bg = (color_reg >> 4) & 0x07u;
        uint32_t bg_half = 0x249u * bg;
        uint32_t bg_word = bg_half | (bg_half << 12);
        for (int i = 0; i < COLS; i++) buf[i] = bg_word;
        render_sprites(vga_line, buf);
        return;
    }

    uint16_t text_y = vga_line - 40;
    uint8_t row     = text_y >> 4;
    uint8_t glyph_y = (text_y >> 1) & 0x07;

    bool cursor_visible = (ctrl_reg & 0x01) && (row == cur_y) && ((frame_cnt & 0x10) != 0);
    uint8_t cx = cur_x;
    const uint8_t *row_ptr = &vram[row * COLS];
    const uint8_t *col_ptr = &cram[row * COLS];

    for (int x = 0; x < COLS; x++) {
        uint8_t c = row_ptr[x];
        uint8_t attr = col_ptr[x];
        uint8_t bits;

        if (c >= 0xA0) {
            bits = font8x8_petscii[c - 0xA0][glyph_y];
        } else if (c >= 0x20 && c <= 0x7F) {
            bits = font8x8[c - 0x20][glyph_y];
        } else {
            bits = 0x00;
        }

        if (((attr & 0x08u) != 0u) ^ (cursor_visible && x == cx)) {
            bits = (uint8_t)~bits;
        }

        uint32_t fg = attr & 0x07u;
        uint32_t bg = (attr >> 4) & 0x07u;
        uint8_t hi_nib = bits >> 4;
        uint8_t lo_nib = bits & 0x0Fu;
        uint32_t hi = nibble_fg_mask[hi_nib] * fg + nibble_bg_mask[hi_nib] * bg;
        uint32_t lo = nibble_fg_mask[lo_nib] * fg + nibble_bg_mask[lo_nib] * bg;
        buf[x] = hi | (lo << 12);
    }

    render_sprites(vga_line, buf);
}

static void core1_vga_main(void) {
    PIO pio = pio0;
    PIO vs_pio = pio1;
    uint sm_hsync = SM_VGA_HSYNC;
    uint sm_vsync = SM_VGA_VSYNC;
    uint sm_rgb   = SM_VGA_RGB;

    int off_hsync = pio_add_program(pio, &vga_hsync_program);
    int off_vsync = pio_add_program(vs_pio, &vga_vsync_program);
    int off_rgb   = pio_add_program(pio, &vga_rgb_program);
    if (off_hsync < 0 || off_vsync < 0 || off_rgb < 0) {
        panic("Failed to load VGA PIO programs");
    }

    pio_gpio_init(pio, PIN_HSYNC);
    pio_gpio_init(vs_pio, PIN_VSYNC);
    for (int i = 0; i < 3; i++) pio_gpio_init(pio, PIN_RGB + i);

    pio_sm_config c_hs = vga_hsync_program_get_default_config(off_hsync);
    sm_config_set_set_pins(&c_hs, PIN_HSYNC, 1);
    sm_config_set_clkdiv(&c_hs, 10.0f);
    pio_sm_set_consecutive_pindirs(pio, sm_hsync, PIN_HSYNC, 1, true);
    pio_sm_init(pio, sm_hsync, off_hsync, &c_hs);

    pio_sm_config c_vs = vga_vsync_program_get_default_config(off_vsync);
    sm_config_set_set_pins(&c_vs, PIN_VSYNC, 1);
    sm_config_set_clkdiv(&c_vs, 10.0f);
    pio_sm_set_consecutive_pindirs(vs_pio, sm_vsync, PIN_VSYNC, 1, true);
    pio_sm_init(vs_pio, sm_vsync, off_vsync, &c_vs);

    pio_sm_config c_rgb = vga_rgb_program_get_default_config(off_rgb);
    sm_config_set_out_pins(&c_rgb, PIN_RGB, 3);
    sm_config_set_out_shift(&c_rgb, true, true, 24);
    sm_config_set_fifo_join(&c_rgb, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c_rgb, 10.0f);
    pio_sm_set_consecutive_pindirs(pio, sm_rgb, PIN_RGB, 3, true);
    pio_sm_init(pio, sm_rgb, off_rgb, &c_rgb);

    pio_sm_put_blocking(vs_pio, sm_vsync, 479);
    pio_sm_put_blocking(pio, sm_rgb, 319);

    int dma_chan = dma_claim_unused_channel(true);
    dma_channel_config dc = dma_channel_get_default_config(dma_chan);
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, true);
    channel_config_set_write_increment(&dc, false);
    channel_config_set_dreq(&dc, pio_get_dreq(pio, sm_rgb, true));
    dma_channel_configure(dma_chan, &dc, &pio->txf[sm_rgb], linebuf[0], COLS, false);

    render_scanline(0, linebuf[0]);
    dma_channel_start(dma_chan);
    pio_sm_set_pins_with_mask(pio, sm_hsync, 1u << PIN_HSYNC, 1u << PIN_HSYNC);
    pio_sm_set_enabled(vs_pio, sm_vsync, true);
    pio_enable_sm_mask_in_sync(pio, (1u << sm_hsync) | (1u << sm_rgb));

    uint16_t next_line = 1;
    uint8_t  buf_idx   = 1;

    while (true) {
        read_regs[0] = 0xFF00u | STATUS_READY | (next_line >= 480 ? STATUS_VBLANK : 0u);
        render_scanline(next_line, linebuf[buf_idx]);
        dma_channel_wait_for_finish_blocking(dma_chan);
        dma_channel_set_read_addr(dma_chan, linebuf[buf_idx], true);

        buf_idx ^= 1;
        if (++next_line >= VGA_LINES) {
            next_line = 0;
            frame_cnt++;
            status_led_frame();
        }
    }
}

// --- CORE 0: Sbernice 65C02 (cteni jede hardwarove pres DMA, Core 0 resi zapisy a auto-inkrement) ---
static void core0_bus_loop(void) {
    bool in_reset = false;
    uint32_t reset_div = 0;

    while (true) {
        poll_vram_read_autoinc();

        if (!(pio1->fstat & (1u << (PIO_FSTAT_RXEMPTY_LSB + SM_BUS_WRITE)))) {
            uint32_t raw = pio1->rxf[SM_BUS_WRITE];
            // Over, ze v okamziku vzorkovani stale platilo /MEM_W=0, /CS=0 a /MEM_R=1
            if ((raw & (1u << PIN_MEM_W)) != 0u ||
                (raw & (1u << PIN_CS)) != 0u ||
                (raw & (1u << PIN_MEM_R)) == 0u) {
                continue;
            }
            uint8_t data = raw & 0xFFu;
            uint8_t reg  = (raw >> 8) & 0x07u;

            switch (reg) {
                case 0: term_putchar(data); break;
                case 1:
                    vram_ptr = (vram_ptr & 0xFF00u) | data;
                    sync_vram_read_regs();
                    break;
                case 2:
                    vram_sel_color = (data & 0x80u) != 0u;
                    vram_ptr = (vram_ptr & 0x00FFu) | ((uint16_t)(data & 0x03u) << 8);
                    sync_vram_read_regs();
                    break;
                case 3:
                    if (vram_ptr < VRAM_SIZE) {
                        if (vram_sel_color) {
                            cram[vram_ptr] = data;
                        } else {
                            vram[vram_ptr] = data;
                            cram[vram_ptr] = current_attr();
                        }
                    }
                    if (++vram_ptr >= VRAM_SIZE) vram_ptr = 0;
                    sync_vram_read_regs();
                    break;
                case 4:
                    if (data < COLS) {
                        cur_x = data;
                        read_regs[4] = 0xFF00u | cur_x;
                    }
                    break;
                case 5:
                    if (data < ROWS) {
                        cur_y = data;
                        read_regs[5] = 0xFF00u | cur_y;
                    }
                    break;
                case 6:
                    color_reg = data;
                    read_regs[6] = 0xFF00u | color_reg;
                    break;
                case 7:
                    if (data == 0x80) {
                        screen_clear();
                    } else {
                        if (data & 0x80) screen_clear();
                        ctrl_reg = data & 0x7F;
                        read_regs[7] = 0xFF00u | ctrl_reg;
                    }
                    break;
            }
            continue;
        }

        if ((++reset_div & 0x3Fu) == 0u) {
            if (!gpio_get(PIN_RESET)) {
                if (!in_reset) {
                    in_reset = true;
                    sprite_rx_state = SPRITE_RX_IDLE;
                    for (uint8_t i = 0; i < SPRITE_COUNT; i++) {
                        sprite_config[i] = 0u;
                    }
                    color_reg = 0x02;
                    ctrl_reg = 0x05;
                    vram_ptr = 0;
                    vram_sel_color = false;
                    screen_clear();
                    read_regs[6] = 0xFF00u | color_reg;
                    read_regs[7] = 0xFF00u | ctrl_reg;
                }
            } else {
                in_reset = false;
            }
        }
    }
}

int main(void) {
    vreg_set_voltage(VREG_VOLTAGE_1_15);
    sleep_ms(1);
    set_sys_clock_khz(252000, true);

    // D0..D7: rizeno z PIO0 (bus_read), cteno z PIO1 (bus_write)
    // Nastaveni budice neni proudova ochrana proti konfliktu na sbernici.
    for (int i = 0; i < 8; i++) {
        pio_gpio_init(pio0, PIN_D0 + i);
        gpio_set_drive_strength(PIN_D0 + i, GPIO_DRIVE_STRENGTH_4MA);
        gpio_pull_down(PIN_D0 + i);
    }
    for (int i = 0; i < 3; i++) {
        gpio_init(PIN_A0 + i);
        gpio_set_dir(PIN_A0 + i, GPIO_IN);
        gpio_pull_down(PIN_A0 + i);
    }
    const uint ctrl_pins[] = {PIN_MEM_R, PIN_CS, PIN_MEM_W, PIN_RESET};
    for (int i = 0; i < 4; i++) {
        gpio_init(ctrl_pins[i]);
        gpio_set_dir(ctrl_pins[i], GPIO_IN);
        gpio_pull_up(ctrl_pins[i]);
    }

    screen_clear();
    term_puts("\x9F\xF6\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF7");
    term_puts("\xF5   \x9E*** \x05COMMODORE PET VGA 40X25 \x9E***    \x9F\xF5");
    term_puts("\xF8\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF4\xF9");
    term_puts("\x1E" "RP2040-ZERO / 65C02 PETSCII READY.\r\r");
    sync_vram_read_regs();
    sync_cursor_regs();
    read_regs[6] = 0xFF00u | color_reg;
    read_regs[7] = 0xFF00u | ctrl_reg;

    // PIO0 SM1: hardwarove cteni ze sbernice 65C02 (/CS=0 & /MEM_R=0) pres retezene DMA
    int off_rd = pio_add_program(pio0, &bus_read_program);
    if (off_rd < 0) panic("Failed to load bus_read PIO program");
    pio_sm_config c_rd = bus_read_program_get_default_config(off_rd);
    sm_config_set_in_pins(&c_rd, PIN_A0);
    sm_config_set_in_shift(&c_rd, false, true, 32);
    sm_config_set_out_pins(&c_rd, PIN_D0, 8);
    sm_config_set_out_shift(&c_rd, true, false, 32);
    sm_config_set_jmp_pin(&c_rd, PIN_CS);
    sm_config_set_clkdiv(&c_rd, 1.0f);
    pio_sm_set_consecutive_pindirs(pio0, SM_BUS_READ, PIN_D0, 8, false);
    pio0->input_sync_bypass |= (1u << PIN_MEM_R);
    pio_sm_init(pio0, SM_BUS_READ, off_rd, &c_rd);

    // Prednacti horni 27 bitu 32B-zarovnane adresy read_regs do registru X a vynuluj OSR
    pio_sm_put_blocking(pio0, SM_BUS_READ, (uint32_t)(uintptr_t)read_regs >> 5);
    pio_sm_exec(pio0, SM_BUS_READ, pio_encode_pull(false, true));
    pio_sm_exec(pio0, SM_BUS_READ, pio_encode_mov(pio_x, pio_osr));
    pio_sm_exec(pio0, SM_BUS_READ, pio_encode_mov(pio_osr, pio_null));

    dma_rd_addr = dma_claim_unused_channel(true);
    dma_rd_data = dma_claim_unused_channel(true);

    dma_channel_config c_rd_data = dma_channel_get_default_config(dma_rd_data);
    channel_config_set_transfer_data_size(&c_rd_data, DMA_SIZE_32);
    channel_config_set_read_increment(&c_rd_data, false);
    channel_config_set_write_increment(&c_rd_data, false);
    channel_config_set_chain_to(&c_rd_data, dma_rd_addr);
    channel_config_set_high_priority(&c_rd_data, true);
    dma_channel_configure(dma_rd_data, &c_rd_data,
                          &pio0->txf[SM_BUS_READ], read_regs, 1, false);

    dma_channel_config c_rd_addr = dma_channel_get_default_config(dma_rd_addr);
    channel_config_set_transfer_data_size(&c_rd_addr, DMA_SIZE_32);
    channel_config_set_read_increment(&c_rd_addr, false);
    channel_config_set_write_increment(&c_rd_addr, false);
    channel_config_set_dreq(&c_rd_addr, pio_get_dreq(pio0, SM_BUS_READ, false));
    channel_config_set_high_priority(&c_rd_addr, true);
    dma_channel_configure(dma_rd_addr, &c_rd_addr,
                          &dma_hw->ch[dma_rd_data].al3_read_addr_trig,
                          &pio0->rxf[SM_BUS_READ], 1, true);

    pio_sm_set_enabled(pio0, SM_BUS_READ, true);

    // PIO1 SM0: zapis ze sbernice 65C02 (/CS=0 & /MEM_W=0)
    int off_bus = pio_add_program(pio1, &bus_write_program);
    if (off_bus < 0) panic("Failed to load bus_write PIO program");
    pio_sm_config c_bus = bus_write_program_get_default_config(off_bus);
    sm_config_set_in_pins(&c_bus, PIN_D0);
    sm_config_set_jmp_pin(&c_bus, PIN_CS);
    sm_config_set_in_shift(&c_bus, false, true, 14);
    sm_config_set_fifo_join(&c_bus, PIO_FIFO_JOIN_RX);
    sm_config_set_clkdiv(&c_bus, 1.0f);
    pio_sm_init(pio1, SM_BUS_WRITE, off_bus, &c_bus);
    pio_sm_set_enabled(pio1, SM_BUS_WRITE, true);

    status_led_init();
    multicore_launch_core1(core1_vga_main);
    core0_bus_loop();
}