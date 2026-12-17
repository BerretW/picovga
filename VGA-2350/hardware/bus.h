#ifndef PICOVGA_HARDWARE_BUS_H
#define PICOVGA_HARDWARE_BUS_H

/** Initialize write-only 65C02 bus capture; data pins remain inputs. */
void bus_init(void);
void bus_core0_loop(void);

#endif
