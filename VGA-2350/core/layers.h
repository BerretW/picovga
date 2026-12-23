#ifndef PICOVGA_LAYERS_H
#define PICOVGA_LAYERS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t x[2], y[2];
    uint8_t mode, mask, transparent;
} LayerView;

enum { LAYER_TERMINAL, LAYER_RGB333, LAYER_RGB332 };
enum { GFX_OK, GFX_BUSY, GFX_INVALID };

void layers_init(void);
void layers_reset(void);
LayerView layers_frame(void);
bool layers_bitmap_available(void);
bool layers_copy_bitmap_rows(unsigned y, bool hires, uint8_t *destination);
bool layers_receive(uint8_t data);
void layers_step(void);
uint8_t layers_response(uint8_t bank);
void layers_publish_render_peak(unsigned microseconds);
void layers_draw_bg(unsigned bg, unsigned y, const LayerView *view, uint8_t *indices,
                    uint8_t *coverage);
void layers_pack_lowres(const LayerView *view, unsigned y, const uint8_t *indices,
                        const uint8_t *coverage, const uint8_t *bitmap_row,
                        const uint16_t *colors,
                        uint16_t backdrop, uint32_t *output);
// The first row y must be even and followed by another active row.
void layers_pack_hires_pair(const LayerView *view, unsigned y, const uint8_t *indices,
                            const uint8_t *coverage, const uint8_t *bitmap_rows,
                            const uint16_t *colors, uint16_t backdrop,
                            uint32_t *first, uint32_t *second);

#endif
