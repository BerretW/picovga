#include "status_led.h"

#include "../config/board_config.h"

void status_led_init(void)
{
    gpio_init(PIN_STATUS_LED);
    gpio_put(PIN_STATUS_LED, false);
    gpio_set_dir(PIN_STATUS_LED, GPIO_OUT);
}

void status_led_update(uint32_t frame_count)
{
    gpio_put(PIN_STATUS_LED, (frame_count >> 5) & 1u);
}
