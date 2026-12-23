#include "vga_pixels.h"
#include <string.h>

#include "../config/video_config.h"

_Static_assert(LOGICAL_WIDTH == LINE_BUFFER_WORDS * 8u,
               "Renderer words must contain exactly one complete scanline");

void vga_palette_row(unsigned int row, uint32_t *destination)
{
    enum { columns = 32 };
    _Static_assert(LOGICAL_WIDTH % columns == 0 && VGA_HEIGHT % VGA_PALETTE_ROWS == 0,
                   "Palette cells must evenly fill the active picture");
    memset(destination, 0, VGA_LINE_WORDS * sizeof(*destination));
    for (unsigned int x = 0; x < LOGICAL_WIDTH; ++x) {
        unsigned int r, g, b;
        if (row < VGA_RAMP_ROWS) {
            unsigned int level = x / (LOGICAL_WIDTH / 8);
            r = (row == 0 || row == 3) ? level : 0;
            g = (row == 1 || row == 3) ? level : 0;
            b = (row == 2 || row == 3) ? level : 0;
        } else {
            unsigned int col = x / (LOGICAL_WIDTH / columns);
            unsigned int y = row - VGA_RAMP_ROWS;
            r = col % 8;
            g = y % 8;
            b = (y / 8) * 4 + col / 8;
        }
        uint32_t rgb = vga_dac_color(r, g, b);
        destination[x / VGA_PIXELS_PER_WORD] |= rgb << (9 * (x % VGA_PIXELS_PER_WORD));
    }
}

void vga_expand_scanline(const uint32_t *source, uint32_t *destination)
{
    static const uint16_t colors[8] = {
        0x000, 0x007, 0x038, 0x03f,
        0x1c0, 0x1c7, 0x1f8, 0x1ff
    };
    uint32_t output = 0;
    unsigned int output_pixels = 0;
    unsigned int output_word = 0;

    for (unsigned int word = 0; word < LINE_BUFFER_WORDS; ++word) {
        uint32_t pixels = source[word];
        for (unsigned int i = 0; i < 8; ++i) {
            output |= (uint32_t)colors[pixels & 7u] << (output_pixels * 9u);
            pixels >>= 3;
            if (++output_pixels == VGA_PIXELS_PER_WORD) {
                destination[output_word++] = output;
                output = 0;
                output_pixels = 0;
            }
        }
    }
    if (output_pixels != 0) {
        destination[output_word] = output;
    }
}

#ifdef PICOVGA_PGA2350
void vga_pack_indices(const uint8_t *indices, const uint16_t *colors, uint32_t *destination)
{
    _Static_assert(LOGICAL_WIDTH % 3 == 2, "Expected two pixels in the final DMA word");
    for (unsigned int i = 0; i < LOGICAL_WIDTH / 3; ++i, indices += 3) {
        *destination++ = colors[indices[0]] | ((uint32_t)colors[indices[1]] << 9) |
                         ((uint32_t)colors[indices[2]] << 18);
    }
    *destination = colors[indices[0]] | ((uint32_t)colors[indices[1]] << 9);
}
#endif
