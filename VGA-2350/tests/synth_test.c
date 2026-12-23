#include "../core/synth.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { MID = SYNTH_MID };
static uint32_t samples[32000], reference[32000];
static SynthConfig cfg;
static SynthState state;

static void cmd(unsigned op, const uint8_t *p, unsigned n)
{
    assert(synth_command(&cfg, (uint8_t)op, p, n) == SYNTH_OK);
}
static void master(uint8_t on) { cmd(SYNTH_MASTER, &on, 1); }
static void voice(unsigned v, unsigned hz, unsigned levels, unsigned flags)
{
    uint8_t p[] = {(uint8_t)v, (uint8_t)hz, (uint8_t)(hz >> 8),
                   (uint8_t)levels, (uint8_t)flags};
    cmd(SYNTH_VOICE, p, sizeof(p));
}
static void noise(uint8_t group, unsigned hz)
{
    uint8_t p[] = {group, (uint8_t)hz, (uint8_t)(hz >> 8)};
    cmd(SYNTH_NOISE, p, sizeof(p));
}
static void env(uint8_t group, uint8_t shape)
{
    uint8_t p[] = {group, shape, 2, 0};
    cmd(SYNTH_ENV, p, sizeof(p));
}
static void render(unsigned n) { synth_render(&state, &cfg, samples, n); }
static unsigned left(unsigned i) { return samples[i] & 65535u; }
static unsigned right(unsigned i) { return samples[i] >> 16; }

static void test_packets(void)
{
    synth_reset(&cfg);
    voice(5, 440, 0x12, 7);
    SynthConfig before = cfg;
    uint8_t data[] = {6, 0, 0, 0, 0};
    assert(synth_command(&cfg, 99, 0, 0) == SYNTH_BAD_OP);
    assert(synth_command(&cfg, SYNTH_VOICE, 0, 5) == SYNTH_BAD_LENGTH);
    assert(synth_command(&cfg, SYNTH_ALL_OFF, data, 1) == SYNTH_BAD_LENGTH);
    assert(synth_command(&cfg, SYNTH_VOICE, data, 4) == SYNTH_BAD_LENGTH);
    assert(synth_command(&cfg, SYNTH_VOICE, data, 5) == SYNTH_BAD_VALUE);
    data[0] = 0; data[2] = 128;
    assert(synth_command(&cfg, SYNTH_VOICE, data, 5) == SYNTH_BAD_VALUE);
    data[2] = 0; data[4] = 8;
    assert(synth_command(&cfg, SYNTH_VOICE, data, 5) == SYNTH_BAD_VALUE);
    assert(synth_command(&cfg, SYNTH_NOISE, data, 3) == SYNTH_BAD_VALUE);
    assert(synth_command(&cfg, SYNTH_ENV, data, 4) == SYNTH_BAD_VALUE);
    data[0] = 2;
    assert(synth_command(&cfg, SYNTH_MASTER, data, 1) == SYNTH_BAD_VALUE);
    assert(synth_command(&cfg, SYNTH_TRIGGER, data, 1) == SYNTH_BAD_VALUE);
    assert(!memcmp(&before, &cfg, sizeof(cfg)));
}

static void test_tones(void)
{
    synth_reset(&cfg);
    voice(0, 440, 0x0f, 1);
    render(64);
    for (unsigned i = 0; i < 64; ++i) assert(left(i) == MID && right(i) == MID);
    master(1);
    render(SYNTH_RATE);
    unsigned falling = 0;
    for (unsigned i = 0; i < SYNTH_RATE; ++i) {
        assert(right(i) == MID);
        assert(left(i) == MID + 75 || left(i) == MID - 75);
        if (i && left(i) < left(i - 1)) ++falling;
    }
    assert(falling == 440);
    for (unsigned v = 0; v < SYNTH_VOICES; ++v) voice(v, 16000, 255, 1);
    render(2);
    assert(left(0) == MID + 450 && right(0) == MID + 450);
    assert(left(1) == MID - 450 && right(1) == MID - 450);
    master(0);
    render(17);
    assert(samples[16] == MID * 0x10001u);
    master(1);
    render(1);
    assert(left(0) == MID + 450);
    for (unsigned v = 0; v < SYNTH_VOICES; ++v) voice(v, 0, 255, 7);
    render(1);
    assert(samples[0] == MID * 0x10001u);
}

static void test_noise(void)
{
    for (unsigned pass = 0; pass < 3; ++pass) {
        cmd(SYNTH_ALL_OFF, 0, 0);
        master(1);
        voice(0, 1, 15, 2);
        voice(3, 1, 240, 2);
        noise(0, 16000);
        noise(1, pass == 2 ? 1000 : 8000);
        if (pass == 1) {
            render(57);
            synth_render(&state, &cfg, samples + 57, 1024 - 57);
        } else render(1024);
        unsigned changed = 0, flips = 0;
        for (unsigned i = 0; i < 1024; ++i) {
            assert(left(i) == MID - 75 || left(i) == MID + 75);
            assert(right(i) == MID - 75 || right(i) == MID + 75);
            if (i && left(i) != left(i - 1)) ++flips;
            if (i % 2) assert(left(i) == left(i - 1));
            if (pass) {
                assert(left(i) == (reference[i] & 65535u));
                if (reference[i] != samples[i]) ++changed;
            }
        }
        assert(flips > 100);
        if (!pass) memcpy(reference, samples, 1024 * sizeof(*samples));
        else if (pass == 1) assert(!changed);
        else assert(changed > 100);
    }
    synth_reset(&cfg);
    master(1);
    voice(0, 16000, 15, 3);
    noise(0, 1);
    render(2);
    assert(left(0) == MID + 75 && left(1) == MID);
}

static void test_envelopes(void)
{
    synth_reset(&cfg);
    master(1);
    voice(1, 1, 15, 5);
    voice(5, 1, 240, 5);
    env(0, 0);
    env(1, 129);
    render(70);
    for (unsigned i = 0; i < 70; ++i) {
        unsigned step = i / 2;
        assert(left(i) == MID + 5 * (step > 15 ? 15 : step));
        assert(right(i) == MID + 5 * (15 - step % 16));
    }
    uint8_t g = 0;
    cmd(SYNTH_TRIGGER, &g, 1);
    render(1);
    assert(left(0) == MID && right(0) == MID + 5 * 12);
    env(0, 130);
    env(1, 2);
    render(150);
    for (unsigned i = 0; i < 150; ++i) {
        unsigned step = i / 2, tri = step % 30;
        assert(left(i) == MID + 5 * (tri > 15 ? 30 - tri : tri));
        assert(right(i) == MID + 5 * (step > 30 ? 0 : step > 15 ? 30 - step : step));
    }
}

int main(void)
{
    test_packets();
    test_tones();
    test_noise();
    test_envelopes();
    puts("synth: PASS");
    return 0;
}
