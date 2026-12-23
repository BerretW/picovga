#include "config/board_config.h"
#include "hardware/vga.h"
#include "hardware/clocks.h"
#include "hardware/pwm.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

enum { PWM_MID = 252, AMPLITUDE = 12 };

static void play_tone(uint pin, uint half_period_us, uint cycles)
{
    absolute_time_t edge = get_absolute_time();
    for (uint i = 0; i < cycles * 2u; ++i) {
        pwm_set_gpio_level(pin, (i & 1u) ? PWM_MID - AMPLITUDE : PWM_MID + AMPLITUDE);
        edge = delayed_by_us(edge, half_period_us);
        sleep_until(edge);
    }
    pwm_set_gpio_level(pin, PWM_MID);
}

int main(void)
{
    set_sys_clock_khz(SYSTEM_CLOCK_KHZ, true);
    multicore_launch_core1(vga_core1_main);

    // GP30 and GP31 share one PWM slice; 250 kHz carrier, silence at 50%.
    uint slice = pwm_gpio_to_slice_num(PIN_AUDIO_LEFT);
    pwm_config config = pwm_get_default_config();
    pwm_config_set_wrap(&config, 2 * PWM_MID - 1);
    pwm_init(slice, &config, false);
    pwm_set_both_levels(slice, PWM_MID, PWM_MID);
    gpio_set_function(PIN_AUDIO_LEFT, GPIO_FUNC_PWM);
    gpio_set_function(PIN_AUDIO_RIGHT, GPIO_FUNC_PWM);
    pwm_set_enabled(slice, true);

    while (true) {
        play_tone(PIN_AUDIO_LEFT, 1000, 500);
        sleep_ms(250);
        play_tone(PIN_AUDIO_RIGHT, 500, 1000);
        sleep_ms(750);
    }
}
