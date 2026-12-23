#ifndef PICOVGA_HARDWARE_BUS_SAMPLE_H
#define PICOVGA_HARDWARE_BUS_SAMPLE_H

#include <stdbool.h>
#include <stdint.h>

#include "../config/board_config.h"

#define BUS_RAW_MEM_R_BIT (PIN_MEM_R - BUS_SAMPLE_BASE)
#define BUS_RAW_CS_BIT (PIN_CS - BUS_SAMPLE_BASE)
#define BUS_RAW_RESET_BIT (PIN_RESET - BUS_SAMPLE_BASE)
#define BUS_RAW_PHI2_BIT (PIN_PHI2 - BUS_SAMPLE_BASE)
#define BUS_RAW_DATA_SHIFT (PIN_D0 - BUS_SAMPLE_BASE)
#define BUS_RAW_ADDRESS_SHIFT (PIN_A0 - BUS_SAMPLE_BASE)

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
    *register_id = (raw >> BUS_RAW_ADDRESS_SHIFT) & ((1u << BUS_ADDRESS_BITS) - 1u);
    return true;
}

#endif
