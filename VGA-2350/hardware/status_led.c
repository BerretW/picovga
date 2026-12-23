#include "status_led.h"

#include "../config/board_config.h"
#include "pico/stdlib.h"

void status_led_init(void)
{
#ifdef PIN_STATUS_LED
    gpio_init(PIN_STATUS_LED);
    gpio_put(PIN_STATUS_LED, false);
    gpio_set_dir(PIN_STATUS_LED, GPIO_OUT);
#endif
}

void status_led_update(uint32_t frame_count)
{
#ifdef PIN_STATUS_LED
    gpio_put(PIN_STATUS_LED, (frame_count >> 5) & 1u);
#else
    (void)frame_count;
#endif
}
