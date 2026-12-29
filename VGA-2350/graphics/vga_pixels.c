#include "vga_pixels.h"
#include <string.h>

#include "../config/video_config.h"

_Static_assert(LOGICAL_WIDTH == LINE_BUFFER_WORDS * 8u,
               "Scanline words must hold exactly one complete line");

#ifdef PICOVGA_RP2040
void vga_pack_indices(const uint8_t *indices, const uint16_t *colors, uint32_t *destination)
{
    for (unsigned int word = 0; word < LINE_BUFFER_WORDS; ++word, indices += 8) {
        uint32_t output = 0;
        for (unsigned int i = 0; i < 8; ++i)
            output |= (uint32_t)colors[indices[i]] << (3u * i);
        destination[word] = output;
    }
}
#else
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

void vga_pack_indices(const uint8_t *indices, const uint16_t *colors, uint32_t *destination)
{
    _Static_assert(LOGICAL_WIDTH % 3 == 2, "Expected two pixels in the final DMA word");
    for (unsigned int i = 0; i < LOGICAL_WIDTH / 3; ++i, indices += 3) {
        *destination++ = colors[indices[0]] | ((uint32_t)colors[indices[1]] << 9) |
                         ((uint32_t)colors[indices[2]] << 18);
    }
    *destination = colors[indices[0]] | ((uint32_t)colors[indices[1]] << 9);
}
void vga_pack_indices80(const uint8_t *indices, const uint16_t *colors, uint32_t *destination)
{
    _Static_assert(VGA_WIDTH % 3 == 1, "Expected one pixel in the final DMA word");
    for (unsigned i = 0; i < VGA_WIDTH / 3; ++i, indices += 3) {
        *destination++ = colors[indices[0]] | ((uint32_t)colors[indices[1]] << 9) |
                         ((uint32_t)colors[indices[2]] << 18);
    }
    *destination = colors[indices[0]];
}
#endif
