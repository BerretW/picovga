/* Carriers without audio output and SD slot keep the same protocol: every
 * audio or storage request completes with an "unsupported" result. */
#include "storage.h"
#include "synth.h"
#include "../hardware/audio.h"

static uint8_t audio_result, phase;

void audio_init(void) { audio_reset(); }
void audio_reset(void) { audio_result = SYNTH_OK; }
uint8_t audio_status(void) { return audio_result; }

void audio_command(uint8_t op, const uint8_t *payload, unsigned n)
{
    (void)op;
    (void)payload;
    (void)n;
    audio_result = SYNTH_UNSUPPORTED;
}

void storage_init(void) { storage_reset(); }
void storage_reset(void) { phase = ST_IDLE; }
bool storage_poll(void) { return false; }
bool storage_cancelled(void) { return false; }

void storage_command(uint8_t op, const uint8_t *payload, unsigned n)
{
    (void)payload;
    if (phase != ST_ERROR) phase = ST_ERROR;
    else if (op == ST_ACK && n == 0) phase = ST_IDLE;
}

uint8_t storage_response(uint8_t bank)
{
    if (bank == 4) return phase;
    return bank == 5 && phase == ST_ERROR ? ST_UNSUPPORTED : 0;
}
