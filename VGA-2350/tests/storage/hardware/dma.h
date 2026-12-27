#ifndef TEST_HARDWARE_DMA_H
#define TEST_HARDWARE_DMA_H

#include <stdint.h>

typedef unsigned int uint;
typedef struct {
    uint32_t intr;
    struct { uintptr_t read_addr; } ch[16];
} test_dma_hw;
extern test_dma_hw *const dma_hw;

#endif
