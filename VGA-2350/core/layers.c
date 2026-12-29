#include "layers.h"
#include "../graphics/vga_pixels.h"
#include <string.h>
#if PICO_ON_DEVICE
#include "pico/critical_section.h"
static critical_section_t lock;
#define ENTER() critical_section_enter_blocking(&lock)
#define LEAVE() critical_section_exit(&lock)
#else
#define ENTER() ((void)0)
#define LEAVE() ((void)0)
#endif

#ifdef PICOVGA_RP2040
// Two 3-bit DAC colors per byte; there is no SRAM or DAC for the RGB332 mode.
static volatile uint8_t bitmap[320 * 240 / 2];
static inline uint16_t lo_get(unsigned i) { return (bitmap[i / 2] >> ((i & 1) * 4)) & 7u; }
static inline void lo_set(unsigned i, uint16_t color)
{
    unsigned shift = (i & 1) * 4;
    bitmap[i / 2] = (uint8_t)((bitmap[i / 2] & ~(15u << shift)) | (color << shift));
}
#else
// The two bitmap formats alias the same SRAM; RGB333 is stored in DAC order.
static union {
    volatile uint8_t hi[640 * 480];
    volatile uint16_t lo[320 * 240];
} bitmap;
static uint16_t rgb332[256];
static inline uint16_t lo_get(unsigned i) { return bitmap.lo[i] & 511u; }
static inline void lo_set(unsigned i, uint16_t color) { bitmap.lo[i] = color; }
#endif
static volatile uint16_t maps[2][64 * 64];
// Four packed bytes per row; the RP2040/RP2350 are little-endian. Keep
// byte-granular CPU uploads/readback, but fetch a whole row in one aligned
// load on the scanline path (no expansion buffer or extra SRAM).
static volatile union {
    uint8_t bytes[PICOVGA_TILE_COUNT * 32u];
    uint32_t rows[PICOVGA_TILE_COUNT * 8u];
} tiles;
_Static_assert(sizeof(tiles) == PICOVGA_TILE_COUNT * 32u, "Tile atlas size");
static LayerView staged, published;
static uint32_t cursor;
static uint8_t target, status, result;
static volatile uint8_t render_peak_us;
static struct {
    unsigned x, y, width, height, dx;
    uint16_t color;
} fill;
static struct {
    uint8_t phase, op, len, used, data[128];
} rx;

static unsigned le16(const uint8_t *p) { return p[0] | ((unsigned)p[1] << 8); }
static unsigned width(void) { return staged.mode == LAYER_RGB332 ? 640u : 320u; }
static unsigned height(void) { return staged.mode == LAYER_RGB332 ? 480u : 240u; }
static bool valid_rgb(const uint8_t *p) { return !(p[0] & 0x88) && p[1] < 8; }
static uint16_t rgb(const uint8_t *p) { return vga_dac_color(p[1], p[0] >> 4, p[0] & 7); }

void layers_reset(void)
{
    staged = (LayerView){0};
    ENTER();
    published = staged;
    LEAVE();
    rx.phase = 0;
    target = 0;
    cursor = 0;
    status = GFX_OK;
    result = 0;
    fill.height = 0;
}

void layers_init(void)
{
#if PICO_ON_DEVICE
    critical_section_init(&lock);
#endif
#ifndef PICOVGA_RP2040
    static const uint8_t blue[4] = {0, 2, 5, 7};
    for (unsigned i = 0; i < 256; i++)
        rgb332[i] = vga_dac_color(i >> 5, (i >> 2) & 7, blue[i & 3]);
#endif
    layers_reset();
}

LayerView layers_frame(void)
{
    ENTER();
    LayerView v = published;
    LEAVE();
    return v;
}

void layers_publish_render_peak(unsigned us)
{
    render_peak_us = (uint8_t)(us < 255 ? us : 255);
}

uint8_t layers_response(uint8_t bank)
{
    return bank == 1 ? status : bank == 2 ? result : bank == 3 ? render_peak_us : 255;
}

static unsigned capacity(unsigned t)
{
    if (t == 0)
        return staged.mode == LAYER_TERMINAL ? 0
               : staged.mode == LAYER_RGB332 ? 640 * 480
                                             : 320 * 240 * 2;
    if (t <= 2)
        return 8192;
    return t == 3 ? PICOVGA_TILE_COUNT * 32u : 0;
}

static bool write_block(const uint8_t *p, unsigned n)
{
    unsigned size = capacity(target);
    if (!n || cursor > size || n > size - cursor)
        return false;
    if (target == 3) {
        for (unsigned i = 0; i < n; i++)
            tiles.bytes[cursor + i] = p[i];
#ifndef PICOVGA_RP2040
    } else if (target == 0 && staged.mode == LAYER_RGB332) {
        for (unsigned i = 0; i < n; i++)
            bitmap.hi[cursor + i] = p[i];
#endif
    } else {
        if ((cursor | n) & 1)
            return false;
        for (unsigned i = 0; i < n; i += 2) {
            if (target ? (p[i + 1] & 0xc0u) : !valid_rgb(p + i)) {
                return false;
            }
        }
        for (unsigned i = 0; i < n; i += 2) {
            if (target)
                maps[target - 1][(cursor + i) / 2] = le16(p + i);
            else
                lo_set((cursor + i) / 2, rgb(p + i));
        }
    }
    cursor += n;
    return true;
}

static bool execute(unsigned op, const uint8_t *p, unsigned n)
{
    if (fill.height)
        return false;
    switch (op) {
    case 0: // Stage output mode, visibility and overlay policy.
        if (n != 3 || p[0] > LAYER_MODE_MAX || p[1] > 63 || p[2] > 1)
            return false;
        staged.mode = p[0];
        staged.mask = p[1];
        staged.transparent = p[2];
        return true;
    case 1:
        if (n != 5 || p[0] > 1 || le16(p + 1) > 511 || le16(p + 3) > 511)
            return false;
        staged.x[p[0]] = le16(p + 1);
        staged.y[p[0]] = le16(p + 3);
        return true;
    case 2:
        if (n)
            return false;
        ENTER();
        published = staged;
        LEAVE();
        return true;
    case 3:
        if (n != 4)
            return false;
        {
            unsigned a = le16(p + 1) | ((unsigned)p[3] << 16);
            if (a >= capacity(p[0]))
                return false;
            target = p[0];
            cursor = a;
            return true;
        }
    case 4:
        return write_block(p, n);
    case 5:
        if (n || cursor >= capacity(target))
            return false;
        if (target == 3) {
            result = tiles.bytes[cursor];
        }
#ifndef PICOVGA_RP2040
        else if (!target && staged.mode == LAYER_RGB332)
            result = bitmap.hi[cursor];
#endif
        else {
            unsigned v = target ? maps[target - 1][cursor / 2]
                                : vga_dac_rgb333(lo_get(cursor / 2));
            result = (uint8_t)(v >> ((cursor & 1) * 8));
        }
        cursor++;
        return true;
    case 6:   // Point.
    case 7: { // Rectangle, progressed by bus_core0_loop.
        unsigned header = op == 6 ? 4 : 8;
        if (!staged.mode || n != header + (staged.mode == LAYER_RGB332 ? 1 : 2))
            return false;
        unsigned x = le16(p), y = le16(p + 2), w = op == 6 ? 1 : le16(p + 4),
                 h = op == 6 ? 1 : le16(p + 6);
        if (!w || !h || x + w > width() || y + h > height())
            return false;
        if (staged.mode == LAYER_RGB333 && !valid_rgb(p + header))
            return false;
        uint16_t c = staged.mode == LAYER_RGB332 ? p[header] : rgb(p + header);
        if (op == 6) {
#ifndef PICOVGA_RP2040
            if (staged.mode == LAYER_RGB332)
                bitmap.hi[y * 640 + x] = (uint8_t)c;
            else
#endif
                lo_set(y * 320 + x, c);
        } else {
            fill.x = x;
            fill.y = y;
            fill.width = w;
            fill.height = h;
            fill.dx = 0;
            fill.color = c;
        }
        return true;
    }
    default:
        return false;
    }
}

bool layers_receive(uint8_t data)
{
    if (!rx.phase) {
        rx.op = data;
        rx.phase = 1;
        return false;
    }
    if (rx.phase == 1) {
        rx.len = data;
        rx.used = 0;
        rx.phase = 2;
        if (data)
            return false;
    } else {
        if (rx.used < sizeof(rx.data))
            rx.data[rx.used] = data;
        if (++rx.used != rx.len)
            return false;
    }
    rx.phase = 0;
    if (!fill.height) {
        bool ok = rx.len <= sizeof(rx.data) && execute(rx.op, rx.data, rx.len);
        status = !ok ? GFX_INVALID : fill.height ? GFX_BUSY : GFX_OK;
    }
    return true;
}

void layers_step(void)
{
    if (!fill.height)
        return;
    unsigned n = fill.width - fill.dx;
    if (n > 16)
        n = 16;
    unsigned pos = fill.y * width() + fill.x + fill.dx;
#ifndef PICOVGA_RP2040
    if (staged.mode == LAYER_RGB332)
        for (unsigned i = 0; i < n; i++)
            bitmap.hi[pos + i] = (uint8_t)fill.color;
    else
#endif
        for (unsigned i = 0; i < n; i++)
            lo_set(pos + i, fill.color);
    fill.dx += n;
    if (fill.dx == fill.width) {
        fill.dx = 0;
        fill.y++;
        if (!--fill.height)
            status = GFX_OK;
    }
}

static inline void draw_four(uint32_t pixels, uint32_t base, uint8_t *idx, uint8_t *cov)
{
    if (!pixels) return;
    // Each nonzero nibble carries into bit 4 of its own byte (never its neighbour).
    uint32_t occupied = ((pixels + 0x0f0f0f0fu) >> 4) & 0x01010101u;
    uint32_t select = occupied * 255u;
    uint32_t prior, coverage;
    memcpy(&prior, idx, 4);
    memcpy(&coverage, cov, 4);
    prior = (prior & ~select) | ((base | pixels) & select);
    coverage |= occupied;
    memcpy(idx, &prior, 4);
    memcpy(cov, &coverage, 4);
}

// Expand the low two packed bytes into four independent pixel bytes.
static inline uint32_t unpack_tile_half(uint32_t raw)
{
    uint32_t pairs = (raw & 255u) | ((raw & 0xff00u) << 8);
    return ((pairs >> 4) & 0x000f000fu) | ((pairs & 0x000f000fu) << 8);
}

void layers_draw_bg(unsigned bg, unsigned y, const LayerView *v, uint8_t *idx, uint8_t *cov)
{
    unsigned sy = (y + v->y[bg]) & 511, sx = v->x[bg], x = 0;
    while (x < 320) {
        unsigned cell = maps[bg][(sy >> 3) * 64 + ((sx >> 3) & 63)];
        unsigned tile = (cell & 255u) | ((cell >> 4) & 0x300u);
        uint32_t raw = tiles.rows[tile * 8u + (sy & 7u)];
        uint32_t row[2] = {unpack_tile_half(raw), unpack_tile_half(raw >> 16)};
        uint8_t base = (uint8_t)((cell & 0x0f00u) >> 4);
        if (!(sx & 7) && x <= 312) {
            uint32_t repeated = base * 0x01010101u;
            draw_four(row[0], repeated, idx+x, cov+x);
            draw_four(row[1], repeated, idx+x+4, cov+x+4);
            x += 8;
            sx += 8;
            continue;
        }
        for (unsigned i = sx & 7; i < 8 && x < 320; i++, x++, sx++) {
            unsigned ink = (row[i/4] >> ((i&3)*8)) & 15;
            if (ink) {
                idx[x] = base | ink;
                cov[x] = 1;
            }
        }
    }
}

static inline uint32_t lo_pixel(unsigned x, int row, const uint8_t *idx,
                                const uint8_t *cov, const uint16_t *colors, uint16_t backdrop)
{
    return cov[x] ? colors[idx[x]] : row >= 0 ? lo_get((unsigned)row + x) : backdrop;
}

#ifdef PICOVGA_RP2040
void layers_pack_lowres(const LayerView *v, unsigned y, const uint8_t *idx, const uint8_t *cov,
                        const uint16_t *colors, uint16_t backdrop, uint32_t *out)
{
    int row = (v->mask & 1) ? (int)(y / 2) * 320 : -1;
    for (unsigned x = 0; x < 320; x += 8) {
        uint32_t word = 0;
        for (unsigned i = 0; i < 8; ++i)
            word |= lo_pixel(x + i, row, idx, cov, colors, backdrop) << (3 * i);
        *out++ = word;
    }
}
#else

static inline void hi_pair_rows(unsigned x, const volatile uint8_t *h, const uint8_t *idx,
                                const uint8_t *cov, const uint16_t *colors, uint16_t backdrop,
                                bool show, uint32_t *first, uint32_t *second)
{
    if (cov[x] || !show) {
        uint32_t c = cov[x] ? colors[idx[x]] : backdrop;
        *first = *second = c | (c << 9);
    } else {
        *first = rgb332[h[2 * x]] | ((uint32_t)rgb332[h[2 * x + 1]] << 9);
        *second = rgb332[h[640 + 2 * x]] | ((uint32_t)rgb332[h[641 + 2 * x]] << 9);
    }
}

void layers_pack_hires_pair(const LayerView *v, unsigned y, const uint8_t *idx,
                            const uint8_t *cov, const uint16_t *colors, uint16_t backdrop,
                            uint32_t *first, uint32_t *second)
{
    const volatile uint8_t *h = bitmap.hi + y * 640;
    bool show = (v->mask & 1) != 0;
    unsigned x = 0;
    for (; x + 2 < 320; x += 3) {
        uint32_t a0, a1, b0, b1, c0, c1;
        hi_pair_rows(x, h, idx, cov, colors, backdrop, show, &a0, &a1);
        hi_pair_rows(x + 1, h, idx, cov, colors, backdrop, show, &b0, &b1);
        hi_pair_rows(x + 2, h, idx, cov, colors, backdrop, show, &c0, &c1);
        *first++ = a0 | ((b0 & 511u) << 18);
        *first++ = (b0 >> 9) | (c0 << 9);
        *second++ = a1 | ((b1 & 511u) << 18);
        *second++ = (b1 >> 9) | (c1 << 9);
    }
    uint32_t a0, a1, b0, b1;
    hi_pair_rows(x, h, idx, cov, colors, backdrop, show, &a0, &a1);
    hi_pair_rows(x + 1, h, idx, cov, colors, backdrop, show, &b0, &b1);
    *first++ = a0 | ((b0 & 511u) << 18);
    *first = b0 >> 9;
    *second++ = a1 | ((b1 & 511u) << 18);
    *second = b1 >> 9;
}

void layers_pack_lowres(const LayerView *v, unsigned y, const uint8_t *idx, const uint8_t *cov,
                        const uint16_t *colors, uint16_t backdrop, uint32_t *out)
{
    int row = (v->mask & 1) ? (int)(y / 2) * 320 : -1;
    unsigned x = 0;
    for (; x + 2 < 320; x += 3) {
        *out++ = lo_pixel(x,row,idx,cov,colors,backdrop) |
                 (lo_pixel(x+1,row,idx,cov,colors,backdrop) << 9) |
                 (lo_pixel(x+2,row,idx,cov,colors,backdrop) << 18);
    }
    *out = lo_pixel(x,row,idx,cov,colors,backdrop) |
           (lo_pixel(x+1,row,idx,cov,colors,backdrop) << 9);
}
#endif
