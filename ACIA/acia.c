#include "acia.h"

static bool receive_irq_enabled(const acia_t *acia)
{
    return (acia->command & 0x03u) == 0x01u;
}

void acia_init(acia_t *acia)
{
    acia->rx_generation = 0;
    acia->irq_generation = 0;
    acia_reset(acia);
}

void acia_reset(acia_t *acia)
{
    acia->data = 0;
    acia->status = ACIA_STATUS_TDRE | ACIA_STATUS_DSR | ACIA_STATUS_DCD;
    acia->command = 0;
    acia->control = 0;
    acia->rx_generation = (acia->rx_generation + 1u) & 0x3fu;
    acia->irq_generation = (acia->irq_generation + 1u) & 0x3fu;
}

static void raise_irq(acia_t *acia)
{
    if (!(acia->status & ACIA_STATUS_IRQ)) {
        acia->irq_generation = (acia->irq_generation + 1u) & 0x3fu;
        acia->status |= ACIA_STATUS_IRQ;
    }
}

void acia_write(acia_t *acia, uint8_t reg, uint8_t value)
{
    switch (reg) {
    case ACIA_STATUS:
        acia->command &= 0xe0u;
        acia->status &= (uint8_t)~(ACIA_STATUS_OVERRUN | ACIA_STATUS_IRQ);
        break;
    case ACIA_COMMAND: {
        bool was_enabled = receive_irq_enabled(acia);
        acia->command = value;
        if (!was_enabled && receive_irq_enabled(acia) &&
            (acia->status & ACIA_STATUS_RDRF)) {
            raise_irq(acia);
        }
        break;
    }
    case ACIA_CONTROL:
        acia->control = value;
        break;
    default:
        break;
    }
}

uint8_t acia_read_tag(const acia_t *acia, uint8_t reg)
{
    uint8_t generation = 0;
    if (reg == ACIA_DATA) generation = acia->rx_generation;
    if (reg == ACIA_STATUS) generation = acia->irq_generation;
    return (uint8_t)((generation << 2) | reg);
}

uint32_t acia_read_word(const acia_t *acia, uint8_t reg)
{
    return ((uint32_t)acia_read_tag(acia, reg) << 24) |
           0xff00u | acia_value(acia, reg);
}

void acia_read_complete(acia_t *acia, uint8_t tag)
{
    uint8_t reg = tag & 3u;
    // A later USB byte or IRQ must not be cleared by an older bus read.
    if (tag != acia_read_tag(acia, reg)) return;
    if (reg == ACIA_DATA) {
        acia->status &= (uint8_t)~(ACIA_STATUS_RDRF | ACIA_STATUS_OVERRUN);
    } else if (reg == ACIA_STATUS) {
        acia->status &= (uint8_t)~ACIA_STATUS_IRQ;
    }
}

bool acia_receive(acia_t *acia, uint8_t value)
{
    if (acia->status & ACIA_STATUS_RDRF) {
        acia->status |= ACIA_STATUS_OVERRUN;
        return false;
    }
    acia->data = value;
    acia->rx_generation = (acia->rx_generation + 1u) & 0x3fu;
    acia->status |= ACIA_STATUS_RDRF;
    if (receive_irq_enabled(acia)) {
        raise_irq(acia);
    }
    return true;
}

void acia_set_tx_ready(acia_t *acia, bool ready)
{
    if (ready) {
        acia->status |= ACIA_STATUS_TDRE;
    } else {
        acia->status &= (uint8_t)~ACIA_STATUS_TDRE;
    }
}

void acia_set_connected(acia_t *acia, bool connected)
{
    if (connected) {
        acia->status &= (uint8_t)~(ACIA_STATUS_DSR | ACIA_STATUS_DCD);
    } else {
        acia->status |= ACIA_STATUS_DSR | ACIA_STATUS_DCD;
    }
}

uint8_t acia_value(const acia_t *acia, uint8_t reg)
{
    switch (reg) {
    case ACIA_DATA: return acia->data;
    case ACIA_STATUS: return acia->status;
    case ACIA_COMMAND: return acia->command;
    case ACIA_CONTROL: return acia->control;
    default: return 0;
    }
}
