#include "synth.h"
#include <string.h>

void synth_reset(SynthConfig *c)
{
    uint32_t id = c->reset_id + 1u;
    memset(c, 0, sizeof(*c));
    c->reset_id = id;
    for (unsigned g = 0; g < 2; ++g) {
        c->groups[g].noise_hz = 1000;
        c->groups[g].step_samples = 320;
    }
}

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)((unsigned)p[0] | ((unsigned)p[1] << 8));
}

uint8_t synth_command(SynthConfig *c, uint8_t op, const uint8_t *p, unsigned n)
{
    static const uint8_t lengths[] = {0, 5, 3, 4, 1, 1};
    if (op >= sizeof(lengths)) return SYNTH_BAD_OP;
    if (n != lengths[op] || (n && !p)) return SYNTH_BAD_LENGTH;
    switch (op) {
    case SYNTH_ALL_OFF:
        synth_reset(c);
        break;
    case SYNTH_VOICE: {
        uint16_t hz = le16(p + 1);
        if (p[0] >= SYNTH_VOICES || hz > SYNTH_RATE / 2 || p[4] > 7) return SYNTH_BAD_VALUE;
        c->voices[p[0]] = (SynthVoice){hz, p[3], p[4]};
        break;
    }
    case SYNTH_NOISE: {
        uint16_t hz = le16(p + 1);
        if (p[0] > 1 || !hz || hz > SYNTH_RATE / 2) return SYNTH_BAD_VALUE;
        c->groups[p[0]].noise_hz = hz;
        break;
    }
    case SYNTH_ENV: {
        uint16_t ticks = le16(p + 2);
        if (p[0] > 1 || (p[1] & 127) > 2 || !ticks) return SYNTH_BAD_VALUE;
        SynthGroup *g = &c->groups[p[0]];
        g->shape = p[1];
        g->step_samples = ticks;
        ++g->trigger;
        break;
    }
    case SYNTH_TRIGGER:
        if (p[0] > 1) return SYNTH_BAD_VALUE;
        ++c->groups[p[0]].trigger;
        break;
    case SYNTH_MASTER:
        if (p[0] > 1) return SYNTH_BAD_VALUE;
        c->enabled = p[0];
        break;
    }
    return SYNTH_OK;
}

void synth_render(SynthState *s, const SynthConfig *c, uint32_t *out, unsigned n)
{
    if (s->reset_id != c->reset_id) {
        memset(s, 0, sizeof(*s));
        s->reset_id = c->reset_id;
        s->groups[0].lfsr = 0x4639;
        s->groups[1].lfsr = 0x753a;
    }
    for (unsigned g = 0; g < 2; ++g) {
        SynthGroupState *gs = &s->groups[g];
        if (gs->trigger != c->groups[g].trigger) {
            gs->trigger = c->groups[g].trigger;
            gs->step = 0;
            gs->ticks = 0;
        }
    }
    if (!c->enabled) {
        for (unsigned i = 0; i < n; ++i) out[i] = SYNTH_MID * 0x10001u;
        return;
    }
    for (unsigned i = 0; i < n; ++i) {
        int left = 0, right = 0;
        for (unsigned g = 0; g < 2; ++g) {
            SynthGroupState *gs = &s->groups[g];
            const SynthGroup *gc = &c->groups[g];
            int noise = (gs->lfsr & 1) ? 1 : -1;
            gs->noise_phase += gc->noise_hz;
            if (gs->noise_phase >= SYNTH_RATE) {
                gs->noise_phase -= SYNTH_RATE;
                gs->lfsr = (uint16_t)((gs->lfsr >> 1) | (((gs->lfsr ^ (gs->lfsr >> 1)) & 1u) << 14));
            }
            unsigned shape = gc->shape & 127;
            int env = gs->step;
            if (shape == 1) env = 15 - env;
            if (shape == 2 && env > 15) env = 30 - env;
            if (++gs->ticks >= gc->step_samples) {
                unsigned end = shape == 2 ? 30u : 15u;
                gs->ticks = 0;
                if (gs->step < end) ++gs->step;
                else if (gc->shape & 128) gs->step = shape == 2 ? 1 : 0;
            }
            for (unsigned v = g * 3; v < g * 3 + 3; ++v) {
                const SynthVoice *vc = &c->voices[v];
                if (!vc->hz) continue;
                int tone = s->phase[v] < SYNTH_RATE / 2 ? 1 : -1;
                s->phase[v] += vc->hz;
                if (s->phase[v] >= SYNTH_RATE) s->phase[v] -= SYNTH_RATE;
                int wave = 0;
                switch (vc->flags & 3) {
                case 1: wave = tone; break;
                case 2: wave = noise; break;
                case 3: wave = (tone + noise) / 2; break;
                }
                wave *= (vc->flags & 4) ? env : 15;
                left += wave * (vc->levels & 15);
                right += wave * (vc->levels >> 4);
            }
        }
        /* Six full-scale voices sum to +/-1350. Headroom prevents clipping. */
        out[i] = (uint32_t)(SYNTH_MID + left / 3) |
                 ((uint32_t)(SYNTH_MID + right / 3) << 16);
    }
}
