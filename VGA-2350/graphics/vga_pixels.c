#include "vga_pixels.h"

#include "../config/video_config.h"

_Static_assert(LOGICAL_WIDTH == LINE_BUFFER_WORDS * 8u,
               "Renderer words must contain exactly one complete scanline");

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
