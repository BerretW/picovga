#ifndef PICOVGA_HARDWARE_BUS_SAMPLE_H
#define PICOVGA_HARDWARE_BUS_SAMPLE_H

#include <stdbool.h>
#include <stdint.h>

#define BUS_RAW_MEM_R_BIT 0u
#define BUS_RAW_CS_BIT 1u
#define BUS_RAW_RESET_BIT 2u
#define BUS_RAW_PHI2_BIT 3u
#define BUS_RAW_DATA_SHIFT 4u
#define BUS_RAW_ADDRESS_SHIFT 14u

static inline bool bus_decode_write(uint32_t raw, uint8_t *data,
                                    uint8_t *register_id)
{
    uint32_t required = (1u << BUS_RAW_MEM_R_BIT) |
                        (1u << BUS_RAW_PHI2_BIT);
#ifndef PICOVGA_IGNORE_BUS_RESET
    required |= (1u << BUS_RAW_RESET_BIT);
#endif
    if ((raw & required) != required || (raw & (1u << BUS_RAW_CS_BIT))) {
        return false;
    }
    *data = (raw >> BUS_RAW_DATA_SHIFT) & 0xFFu;
    *register_id = (raw >> BUS_RAW_ADDRESS_SHIFT) & 0x07u;
    return true;
}

#endif
