#ifndef PICOVGA_HARDWARE_BUS_SAMPLE_H
#define PICOVGA_HARDWARE_BUS_SAMPLE_H

#include <stdbool.h>
#include <stdint.h>

#include "../config/board_config.h"

#define BUS_RAW_MEM_R_BIT (PIN_MEM_R - BUS_SAMPLE_BASE)
#define BUS_RAW_CS_BIT (PIN_CS - BUS_SAMPLE_BASE)
#if PIN_RESET >= BUS_SAMPLE_BASE && PIN_RESET < BUS_SAMPLE_BASE + BUS_SAMPLE_BITS
#define BUS_RAW_RESET_BIT (PIN_RESET - BUS_SAMPLE_BASE)
#endif
#ifdef PIN_MEM_W
#define BUS_RAW_MEM_W_BIT (PIN_MEM_W - BUS_SAMPLE_BASE)
#endif
#define BUS_RAW_PHI2_BIT (PIN_PHI2 - BUS_SAMPLE_BASE)
#define BUS_RAW_DATA_SHIFT (PIN_D0 - BUS_SAMPLE_BASE)
#define BUS_RAW_ADDRESS_SHIFT (PIN_A0 - BUS_SAMPLE_BASE)

static inline bool bus_decode_write(uint32_t raw, uint8_t *data,
                                    uint8_t *register_id)
{
    uint32_t required = (1u << BUS_RAW_MEM_R_BIT) |
                        (1u << BUS_RAW_PHI2_BIT);
#if defined(BUS_RAW_RESET_BIT) && !defined(PICOVGA_IGNORE_BUS_RESET)
    required |= (1u << BUS_RAW_RESET_BIT);
#endif
    uint32_t forbidden = 1u << BUS_RAW_CS_BIT;
#ifdef BUS_RAW_MEM_W_BIT
    forbidden |= 1u << BUS_RAW_MEM_W_BIT;
#endif
    if ((raw & required) != required || (raw & forbidden)) {
        return false;
    }
    *data = (raw >> BUS_RAW_DATA_SHIFT) & 0xFFu;
    *register_id = (raw >> BUS_RAW_ADDRESS_SHIFT) & ((1u << BUS_ADDRESS_BITS) - 1u);
    return true;
}

#endif
