#include "audio.h"
#include "../config/board_config.h"
#include "../core/synth.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"
#include "pico/time.h"

enum { LOG_BLOCK_BYTES = 7, BLOCK_BYTES = 1 << LOG_BLOCK_BYTES,
       FRAMES = BLOCK_BYTES / sizeof(uint32_t), PERIOD_US = 1000000 * FRAMES / SYNTH_RATE };
_Static_assert(PIN_AUDIO_LEFT == 30 && PIN_AUDIO_RIGHT == 31, "Requires PGA2350 stereo PWM A/B");

static SynthConfig desired;
static SynthState synth;
static uint32_t blocks[3][FRAMES] __attribute__((aligned(BLOCK_BYTES)));
static uint32_t silence[FRAMES] __attribute__((aligned(BLOCK_BYTES)));
static uintptr_t volatile next_block;
static uint32_t sink;
static uint data_ch, reload_ch, slice;
static volatile uint8_t error, missed;
static bool started;
static uint32_t generation[3], last_irq_us;
static uintptr_t last_playing;

static void park_pwm(void)
{
    missed = 0;
    last_playing = 0;
    if (!started) return;
    /* A reload already on the bus may still select the old buffer. Divert
     * writes until the ISR sees a buffer from the new generation. */
    dma_channel_set_write_addr(data_ch, &sink, false);
    next_block = (uintptr_t)silence;
    pwm_set_both_levels(slice, SYNTH_MID, SYNTH_MID);
}

void audio_reset(void)
{
    uint32_t irq = save_and_disable_interrupts();
    synth_reset(&desired);
    error = SYNTH_OK;
    park_pwm();
    restore_interrupts(irq);
}

void audio_command(uint8_t op, const uint8_t *payload, unsigned n)
{
    /* Single producer: the higher-priority bus IRQ on this core. */
    error = synth_command(&desired, op, payload, n);
    if (op == SYNTH_ALL_OFF && error == SYNTH_OK) park_pwm();
}

uint8_t audio_status(void)
{
    return (uint8_t)((missed << 4) | error);
}

static void refill(void)
{
    dma_channel_acknowledge_irq1(reload_ch);
    uint32_t irq = save_and_disable_interrupts();
    SynthConfig cfg = desired;
    uintptr_t queued = next_block;
    uintptr_t playing = dma_hw->ch[data_ch].read_addr & ~(uintptr_t)(BLOCK_BYTES - 1);
    restore_interrupts(irq);

    unsigned free_slot = 0;
    bool valid = false;
    for (unsigned k = 0; k < 3; ++k) {
        uintptr_t addr = (uintptr_t)blocks[k];
        if (addr != playing && addr != queued) free_slot = k;
        if (addr == playing && generation[k] == cfg.reset_id) valid = true;
    }
    uint32_t now = time_us_32();
    irq = save_and_disable_interrupts();
    if (cfg.reset_id == desired.reset_id) {
        if (last_playing && (playing == last_playing || now - last_irq_us >= 2u * PERIOD_US)
            && missed < 15) ++missed;
        last_playing = playing;
        last_irq_us = now;
        if (valid)
            dma_channel_set_write_addr(data_ch, &pwm_hw->slice[slice].cc, false);
        else
            pwm_set_both_levels(slice, SYNTH_MID, SYNTH_MID);
    }
    restore_interrupts(irq);

    /* The reload DMA can only switch from 'playing' to 'queued'. Neither
     * points here, even when bus service takes longer than an entire block.
     * A late refill repeats a complete old block, never a half-written one. */
    synth_render(&synth, &cfg, blocks[free_slot], FRAMES);
    irq = save_and_disable_interrupts();
    if (cfg.reset_id == desired.reset_id) {
        generation[free_slot] = cfg.reset_id;
        __dmb();
        next_block = (uintptr_t)blocks[free_slot];
    }
    restore_interrupts(irq);
}

void audio_init(void)
{
    audio_reset();
    for (unsigned i = 0; i < FRAMES; ++i) silence[i] = SYNTH_MID * 0x10001u;
    next_block = (uintptr_t)silence;
    slice = pwm_gpio_to_slice_num(PIN_AUDIO_LEFT);
    pwm_config pwm = pwm_get_default_config();
    pwm_config_set_wrap(&pwm, 2 * SYNTH_MID - 1);
    pwm_init(slice, &pwm, false);
    pwm_set_both_levels(slice, SYNTH_MID, SYNTH_MID);
    gpio_set_function(PIN_AUDIO_LEFT, GPIO_FUNC_PWM);
    gpio_set_function(PIN_AUDIO_RIGHT, GPIO_FUNC_PWM);
    pwm_set_enabled(slice, true);

    data_ch = (uint)dma_claim_unused_channel(true);
    reload_ch = (uint)dma_claim_unused_channel(true);
    uint timer = (uint)dma_claim_unused_timer(true);
    uint div = (clock_get_hz(clk_sys) + SYNTH_RATE / 2) / SYNTH_RATE;
    dma_timer_set_fraction(timer, 1, (uint16_t)div); /* exact 1/7875 at 252 MHz */
    dma_channel_config data = dma_channel_get_default_config(data_ch);
    channel_config_set_transfer_data_size(&data, DMA_SIZE_32);
    channel_config_set_dreq(&data, dma_get_timer_dreq(timer));
    channel_config_set_ring(&data, false, LOG_BLOCK_BYTES);
    channel_config_set_chain_to(&data, reload_ch);
    channel_config_set_high_priority(&data, true);
    dma_channel_configure(data_ch, &data, &pwm_hw->slice[slice].cc, silence, FRAMES, false);

    /* At block end hardware fetches ONE published pointer and starts the
     * next transfer, independent of either CPU. IRQ after reload, not before. */
    dma_channel_config reload = dma_channel_get_default_config(reload_ch);
    channel_config_set_transfer_data_size(&reload, DMA_SIZE_32);
    channel_config_set_read_increment(&reload, false);
    channel_config_set_high_priority(&reload, true);
    dma_channel_configure(reload_ch, &reload, &dma_hw->ch[data_ch].al3_read_addr_trig,
                          &next_block, 1, false);
    dma_channel_acknowledge_irq1(reload_ch);
    dma_channel_set_irq1_enabled(reload_ch, true);
    irq_set_exclusive_handler(DMA_IRQ_1, refill);
    irq_set_priority(DMA_IRQ_1, 0x80); /* Bus IRQ 0x40 preempts mixing. */
    irq_set_enabled(DMA_IRQ_1, true);
    started = true;
    dma_channel_start(data_ch);
}
