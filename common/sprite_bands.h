#ifndef PICOVGA_SPRITE_BANDS_H
#define PICOVGA_SPRITE_BANDS_H

#include <stdbool.h>
#include <stdint.h>

#define SPRITE_BAND_GROUPS ((SPRITE_COUNT + 7u) / 8u)

// One bit per ID in each band. Only the bus core writes the index.
typedef volatile uint8_t SpriteBands
    [(LOGICAL_HEIGHT + SPRITE_SIZE - 1u) / SPRITE_SIZE][SPRITE_BAND_GROUPS];

// Keep this inside the size-optimized RP2350 caller; a separate hot-code copy
// otherwise consumes the PGA2350 build's remaining SRAM.
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline void sprite_bands_mark(SpriteBands bands, uint8_t id,
                                     uint32_t config, unsigned height, bool present)
{
    if (!(config & SPRITE_ENABLED)) return;
    unsigned y = (config >> SPRITE_Y_SHIFT) & 255u;
    unsigned last = y + height - 1u;
    if (last >= LOGICAL_HEIGHT) last = LOGICAL_HEIGHT - 1u;
    uint8_t bit = 1u << (id & 7u);
    for (unsigned i = y / SPRITE_SIZE; i <= last / SPRITE_SIZE; ++i) {
        if (present) bands[i][id / 8u] |= bit;
        else bands[i][id / 8u] &= (uint8_t)~bit;
    }
}

#endif
