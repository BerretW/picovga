#ifndef PICOVGA_HARDWARE_BUS_H
#define PICOVGA_HARDWARE_BUS_H

/** Initialize 65C02 bus capture and experimental PIO/DMA reads. */
void bus_init(void);
void bus_core0_loop(void);

#endif
