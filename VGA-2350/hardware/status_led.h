#ifndef PICOVGA_HARDWARE_STATUS_LED_H
#define PICOVGA_HARDWARE_STATUS_LED_H

#include <stdint.h>

/** Initialize PWM and DMA for the onboard status LED. */
void status_led_init(void);
void status_led_update(uint32_t frame_count);

#endif
