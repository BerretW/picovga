#ifndef ACIA_H
#define ACIA_H

#include <stdbool.h>
#include <stdint.h>

enum {
    ACIA_DATA = 0,
    ACIA_STATUS = 1,
    ACIA_COMMAND = 2,
    ACIA_CONTROL = 3
};

enum {
    ACIA_STATUS_IRQ = 0x80,
    ACIA_STATUS_DSR = 0x40,
    ACIA_STATUS_DCD = 0x20,
    ACIA_STATUS_TDRE = 0x10,
    ACIA_STATUS_RDRF = 0x08,
    ACIA_STATUS_OVERRUN = 0x04
};

typedef struct {
    uint8_t data;
    uint8_t status;
    uint8_t command;
    uint8_t control;
    uint8_t rx_generation;
    uint8_t irq_generation;
} acia_t;

void acia_init(acia_t *acia);
void acia_reset(acia_t *acia);
void acia_write(acia_t *acia, uint8_t reg, uint8_t value);
uint8_t acia_read_tag(const acia_t *acia, uint8_t reg);
uint32_t acia_read_word(const acia_t *acia, uint8_t reg);
void acia_read_complete(acia_t *acia, uint8_t tag);
bool acia_receive(acia_t *acia, uint8_t value);
void acia_set_tx_ready(acia_t *acia, bool ready);
void acia_set_connected(acia_t *acia, bool connected);
uint8_t acia_value(const acia_t *acia, uint8_t reg);

#endif
