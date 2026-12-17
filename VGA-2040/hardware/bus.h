#ifndef PICOVGA_HARDWARE_BUS_H
#define PICOVGA_HARDWARE_BUS_H

/** Initialize PIO and DMA for 65C02 bus reads and writes. */
void bus_init(void);
void bus_core0_loop(void);

#endif
