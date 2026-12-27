#ifndef PICOVGA_SYNTH_H
#define PICOVGA_SYNTH_H

#include <stdint.h>

enum { SYNTH_RATE = 32000, SYNTH_MID = 512, SYNTH_VOICES = 6 };
enum { SYNTH_ALL_OFF, SYNTH_VOICE, SYNTH_NOISE, SYNTH_ENV, SYNTH_TRIGGER, SYNTH_MASTER };
enum { SYNTH_OK, SYNTH_BAD_OP, SYNTH_BAD_LENGTH, SYNTH_BAD_VALUE, SYNTH_UNSUPPORTED };

typedef struct { uint16_t hz; uint8_t levels, flags; } SynthVoice;
typedef struct {
    uint16_t noise_hz, step_samples;
    uint32_t trigger;
    uint8_t shape;
} SynthGroup;
typedef struct {
    SynthVoice voices[SYNTH_VOICES];
    SynthGroup groups[2];
    uint32_t reset_id;
    uint8_t enabled;
} SynthConfig;
typedef struct {
    uint16_t noise_phase, lfsr, ticks;
    uint8_t step;
    uint32_t trigger;
} SynthGroupState;
typedef struct {
    uint32_t reset_id;
    uint16_t phase[SYNTH_VOICES];
    SynthGroupState groups[2];
} SynthState;

/* Zero-initialize both structures before the first reset. */
void synth_reset(SynthConfig *cfg);
uint8_t synth_command(SynthConfig *cfg, uint8_t op, const uint8_t *payload, unsigned n);
/* One coherent configuration per block. PWM compare A (left) is the low halfword. */
void synth_render(SynthState *state, const SynthConfig *cfg, uint32_t *out, unsigned n);

#endif
