#ifndef PICOVGA_HARDWARE_BUS_H
#define PICOVGA_HARDWARE_BUS_H
#include <stdint.h>
#ifdef PICOVGA_PGA2350
uint8_t bus_rx_stalls(void);
#endif

/** Initialize 65C02 bus capture and experimental PIO/DMA reads. */
void bus_init(void);
void bus_core0_loop(void);

#endif
