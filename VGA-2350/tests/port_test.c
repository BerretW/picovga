#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "../config/video_config.h"
#include "../graphics/vga_pixels.h"
#include "../hardware/bus_sample.h"

static void test_pixels(void)
{
    uint32_t source[LINE_BUFFER_WORDS] = {0};
    uint32_t output[VGA_LINE_WORDS + 1u];
    memset(output, 0xFF, sizeof(output));

    for (unsigned int x = 0; x < LOGICAL_WIDTH; ++x) {
        source[x / 8u] |= (x % 8u) << ((x % 8u) * 3u);
    }
    vga_expand_scanline(source, output);

    for (unsigned int x = 0; x < LOGICAL_WIDTH; ++x) {
        uint32_t color = x % 8u;
        uint32_t expected = ((color & 1u) ? 7u : 0u) |
                            ((color & 2u) ? 56u : 0u) |
                            ((color & 4u) ? 448u : 0u);
        assert(((output[x / 3u] >> ((x % 3u) * 9u)) & 0x1FFu) == expected);
    }
    assert((output[VGA_LINE_WORDS - 1u] >> 18u) == 0u);
    assert(output[VGA_LINE_WORDS] == 0xFFFFFFFFu);
}

static void test_bus(void)
{
    const uint32_t controls = (1u << BUS_RAW_MEM_R_BIT) |
                              (1u << BUS_RAW_RESET_BIT) |
                              (1u << BUS_RAW_PHI2_BIT);
    for (uint32_t address = 0; address < 64u; ++address) {
        for (uint32_t value = 0; value < 256u; ++value) {
            uint32_t sample = controls | (address << BUS_RAW_ADDRESS_SHIFT) |
                              (value << BUS_RAW_DATA_SHIFT);
            uint8_t data = 0;
            uint8_t reg = 0;
            assert(bus_decode_write(sample, &data, &reg));
            assert(data == value && reg == address % REGISTER_COUNT);
            assert(!bus_decode_write(sample | (1u << BUS_RAW_CS_BIT), &data, &reg));
            assert(!bus_decode_write(sample & ~(1u << BUS_RAW_MEM_R_BIT), &data, &reg));
#ifdef PICOVGA_IGNORE_BUS_RESET
            assert(bus_decode_write(sample & ~(1u << BUS_RAW_RESET_BIT), &data, &reg));
#else
            assert(!bus_decode_write(sample & ~(1u << BUS_RAW_RESET_BIT), &data, &reg));
#endif
            assert(!bus_decode_write(sample & ~(1u << BUS_RAW_PHI2_BIT), &data, &reg));
        }
    }
}

static void test_palette(void)
{
    uint32_t words[VGA_LINE_WORDS];
    unsigned int counts[512] = {0};
    const unsigned int levels[8] = {0, 4, 2, 6, 1, 5, 3, 7};
    for (unsigned int row = 0; row < VGA_PALETTE_ROWS; ++row) {
        vga_palette_row(row, words);
        for (unsigned int x = 0; x < LOGICAL_WIDTH; ++x) {
            unsigned int bits = (words[x / 3] >> (9 * (x % 3))) & 511u;
            if (row < 4) {
                const unsigned int channels[] = {1, 8, 64, 73};
                assert(bits == levels[x / 40] * channels[row]);
            } else {
                counts[bits]++;
            }
        }
        assert((words[VGA_LINE_WORDS - 1] >> 18) == 0);
    }
    for (unsigned int i = 0; i < 512; ++i) assert(counts[i] == 10);
}

int main(void)
{
    test_palette();
    test_pixels();
    test_bus();
    return 0;
}
