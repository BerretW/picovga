#include "status_led.h"

#include "../config/board_config.h"

#include "hardware/pwm.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"

static int status_led_dma_channel = -1;
static uint32_t led_frames[2][STATUS_LED_FRAME_WORDS];

void status_led_init(void)
{
    uint slice = pwm_gpio_to_slice_num(PIN_STATUS_LED);
    uint channel = pwm_gpio_to_channel(PIN_STATUS_LED);
    uint32_t period =
        clock_get_hz(clk_sys) / STATUS_LED_PWM_FREQUENCY_HZ;
    uint32_t zero =
        (period * STATUS_LED_ZERO_PERCENT / 100u) << (channel * 16u);
    uint32_t one =
        (period * STATUS_LED_ONE_PERCENT / 100u) << (channel * 16u);

    for (uint state = 0; state < 2u; state++) {
        uint32_t color = state ? 0x080000u : 0u;
        for (uint bit = 0; bit < STATUS_LED_COLOR_BITS; bit++) {
            led_frames[state][bit] =
                (color & (1u << (STATUS_LED_COLOR_BITS - 1u - bit))) ?
                one : zero;
        }
        led_frames[state][STATUS_LED_FRAME_WORDS - 1u] = 0;
    }

    pwm_config config = pwm_get_default_config();
    pwm_config_set_wrap(&config, (uint16_t)(period - 1u));
    pwm_init(slice, &config, false);
    pwm_set_both_levels(slice, 0, 0);
    gpio_set_function(PIN_STATUS_LED, GPIO_FUNC_PWM);
    pwm_set_enabled(slice, true);

    status_led_dma_channel = dma_claim_unused_channel(true);
    dma_channel_config dma_config =
        dma_channel_get_default_config(status_led_dma_channel);
    channel_config_set_transfer_data_size(&dma_config, DMA_SIZE_32);
    channel_config_set_read_increment(&dma_config, true);
    channel_config_set_write_increment(&dma_config, false);
    channel_config_set_dreq(&dma_config, pwm_get_dreq(slice));
    dma_channel_configure(status_led_dma_channel, &dma_config,
                          &pwm_hw->slice[slice].cc,
                          led_frames[0], STATUS_LED_FRAME_WORDS, false);
}

void status_led_update(uint32_t frame_count)
{
    static int last_state = -1;
    int state = (frame_count >> 5) & 1u;
    if (state != last_state &&
        !dma_channel_is_busy(status_led_dma_channel)) {
        dma_channel_set_read_addr(status_led_dma_channel,
                                   led_frames[state], false);
        dma_channel_set_trans_count(status_led_dma_channel,
                                     STATUS_LED_FRAME_WORDS, true);
        last_state = state;
    }
}
