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
_Static_assert((PIN_AUDIO_LEFT & 1) == 0, "Left output must be PWM channel A");

/* One stereo frame drives channels A/B of a single slice. Carriers that route
 * the right output to another slice use a second, synchronised DMA pair. */
#define AUDIO_SPLIT ((PIN_AUDIO_LEFT >> 1) != (PIN_AUDIO_RIGHT >> 1))
#if AUDIO_SPLIT
_Static_assert((PIN_AUDIO_RIGHT & 1) == 0, "Right output must be PWM channel A");
#else
_Static_assert(PIN_AUDIO_RIGHT == PIN_AUDIO_LEFT + 1, "Requires stereo PWM A/B");
#endif

static SynthConfig desired;
static SynthState synth;
static uint32_t blocks[3][FRAMES] __attribute__((aligned(BLOCK_BYTES)));
static uint32_t silence[FRAMES] __attribute__((aligned(BLOCK_BYTES)));
static uintptr_t volatile next_block;
static uint32_t sink;
static uint data_ch, reload_ch, slice;
#if AUDIO_SPLIT
static uint32_t right_blocks[3][FRAMES] __attribute__((aligned(BLOCK_BYTES)));
static uintptr_t volatile next_right;
static uint right_data_ch, right_reload_ch, right_slice;
#endif
static volatile uint8_t error, missed;
static bool started;
static uint32_t generation[3], last_irq_us;
static uintptr_t last_playing;

static void set_mid(void)
{
    pwm_set_both_levels(slice, SYNTH_MID, SYNTH_MID);
#if AUDIO_SPLIT
    pwm_set_both_levels(right_slice, SYNTH_MID, SYNTH_MID);
#endif
}

static void park_pwm(void)
{
    missed = 0;
    last_playing = 0;
    if (!started) return;
    /* A reload already on the bus may still select the old buffer. Divert
     * writes until the ISR sees a buffer from the new generation. */
    dma_channel_set_write_addr(data_ch, &sink, false);
    next_block = (uintptr_t)silence;
#if AUDIO_SPLIT
    dma_channel_set_write_addr(right_data_ch, &sink, false);
    next_right = (uintptr_t)silence;
#endif
    set_mid();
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
#if AUDIO_SPLIT
    uintptr_t queued_right = next_right;
    uintptr_t playing_right =
        dma_hw->ch[right_data_ch].read_addr & ~(uintptr_t)(BLOCK_BYTES - 1);
#endif
    restore_interrupts(irq);

    unsigned free_slot = 0;
    bool valid = false;
    for (unsigned k = 0; k < 3; ++k) {
        uintptr_t addr = (uintptr_t)blocks[k];
        bool busy = addr == playing || addr == queued;
#if AUDIO_SPLIT
        uintptr_t right = (uintptr_t)right_blocks[k];
        busy = busy || right == playing_right || right == queued_right;
#endif
        if (!busy) free_slot = k;
        if (addr == playing && generation[k] == cfg.reset_id) valid = true;
    }
    uint32_t now = time_us_32();
    irq = save_and_disable_interrupts();
    if (cfg.reset_id == desired.reset_id) {
        if (last_playing && (playing == last_playing || now - last_irq_us >= 2u * PERIOD_US)
            && missed < 15) ++missed;
        last_playing = playing;
        last_irq_us = now;
        if (valid) {
            dma_channel_set_write_addr(data_ch, &pwm_hw->slice[slice].cc, false);
#if AUDIO_SPLIT
            dma_channel_set_write_addr(right_data_ch, &pwm_hw->slice[right_slice].cc, false);
#endif
        } else {
            set_mid();
        }
    }
    restore_interrupts(irq);

    /* The reload DMA can only switch from 'playing' to 'queued'. Neither
     * points here, even when bus service takes longer than an entire block.
     * A late refill repeats a complete old block, never a half-written one. */
    synth_render(&synth, &cfg, blocks[free_slot], FRAMES);
#if AUDIO_SPLIT
    for (unsigned i = 0; i < FRAMES; ++i)
        right_blocks[free_slot][i] = blocks[free_slot][i] >> 16;
#endif
    irq = save_and_disable_interrupts();
    if (cfg.reset_id == desired.reset_id) {
        generation[free_slot] = cfg.reset_id;
        __dmb();
        next_block = (uintptr_t)blocks[free_slot];
#if AUDIO_SPLIT
        next_right = (uintptr_t)right_blocks[free_slot];
#endif
    }
    restore_interrupts(irq);
}

/* At block end hardware fetches ONE published pointer and starts the
 * next transfer, independent of either CPU. */
static void init_dma_pair(uint data_channel, uint reload_channel, uint dreq,
                          uint pwm_slice, uintptr_t volatile *next)
{
    dma_channel_config data = dma_channel_get_default_config(data_channel);
    channel_config_set_transfer_data_size(&data, DMA_SIZE_32);
    channel_config_set_dreq(&data, dreq);
    channel_config_set_ring(&data, false, LOG_BLOCK_BYTES);
    channel_config_set_chain_to(&data, reload_channel);
    channel_config_set_high_priority(&data, true);
    dma_channel_configure(data_channel, &data, &pwm_hw->slice[pwm_slice].cc,
                          silence, FRAMES, false);

    dma_channel_config reload = dma_channel_get_default_config(reload_channel);
    channel_config_set_transfer_data_size(&reload, DMA_SIZE_32);
    channel_config_set_read_increment(&reload, false);
    channel_config_set_high_priority(&reload, true);
    dma_channel_configure(reload_channel, &reload,
                          &dma_hw->ch[data_channel].al3_read_addr_trig,
                          next, 1, false);
}

void audio_init(void)
{
    audio_reset();
    for (unsigned i = 0; i < FRAMES; ++i) silence[i] = SYNTH_MID * 0x10001u;
    next_block = (uintptr_t)silence;
    pwm_config pwm = pwm_get_default_config();
    pwm_config_set_wrap(&pwm, 2 * SYNTH_MID - 1);
    slice = pwm_gpio_to_slice_num(PIN_AUDIO_LEFT);
    pwm_init(slice, &pwm, false);
    uint32_t slice_mask = 1u << slice;
#if AUDIO_SPLIT
    next_right = (uintptr_t)silence;
    right_slice = pwm_gpio_to_slice_num(PIN_AUDIO_RIGHT);
    pwm_init(right_slice, &pwm, false);
    slice_mask |= 1u << right_slice;
#endif
    set_mid();
    gpio_set_function(PIN_AUDIO_LEFT, GPIO_FUNC_PWM);
    gpio_set_function(PIN_AUDIO_RIGHT, GPIO_FUNC_PWM);
    pwm_set_mask_enabled(pwm_hw->en | slice_mask);

    data_ch = (uint)dma_claim_unused_channel(true);
    reload_ch = (uint)dma_claim_unused_channel(true);
    uint timer = (uint)dma_claim_unused_timer(true);
    uint div = (clock_get_hz(clk_sys) + SYNTH_RATE / 2) / SYNTH_RATE;
    dma_timer_set_fraction(timer, 1, (uint16_t)div); /* exact 1/7875 at 252 MHz */
    uint dreq = dma_get_timer_dreq(timer);
    init_dma_pair(data_ch, reload_ch, dreq, slice, &next_block);
    uint32_t start_mask = 1u << data_ch;
#if AUDIO_SPLIT
    right_data_ch = (uint)dma_claim_unused_channel(true);
    right_reload_ch = (uint)dma_claim_unused_channel(true);
    init_dma_pair(right_data_ch, right_reload_ch, dreq, right_slice, &next_right);
    start_mask |= 1u << right_data_ch;
#endif
    /* IRQ after the left reload only; both pairs run in lockstep. */
    dma_channel_acknowledge_irq1(reload_ch);
    dma_channel_set_irq1_enabled(reload_ch, true);
    irq_set_exclusive_handler(DMA_IRQ_1, refill);
    irq_set_priority(DMA_IRQ_1, 0x80); /* Bus IRQ 0x40 preempts mixing. */
    irq_set_enabled(DMA_IRQ_1, true);
    started = true;
    dma_start_channel_mask(start_mask);
}
