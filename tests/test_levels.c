#include "app_remote.h"
#include <assert.h>
#include <string.h>

static remote_t r;
static uint8_t sample[REMOTE_CHANNELS];

static void start(void)
{
    static const remote_snapshot_t state = {.audio_available = true};
    remote_init(&r);
    remote_snapshot(&r, &state, 0);
    memset(sample, 255, sizeof(sample));
    remote_levels(&r, sample, 0);
}

static float peak_at(uint64_t elapsed)
{
    start();
    remote_levels(&r, sample, 200);
    remote_tick(&r, 200 + elapsed);
    return r.peaks[0];
}

static void test_dropout(void)
{
    assert(peak_at(251) < peak_at(250));
    assert(peak_at(250) >= peak_at(249));
    assert(peak_at(5000) < .001f);
}

static void test_motion(void)
{
    start();
    remote_tick(&r, 16);
    float attack = r.levels[0];
    assert(attack > 0 && attack < 1);
    remote_tick(&r, 32);
    assert(r.levels[0] > attack);
    remote_levels(&r, sample, 150);
    remote_tick(&r, 300);
    assert(r.levels[31] > .985f && r.levels[31] < .995f);
    memset(sample, 0, sizeof(sample));
    sample[32] = 255;
    remote_levels(&r, sample, 300);
    remote_tick(&r, 316);
    assert(1 - r.levels[0] < attack && r.peaks[0] > r.levels[0]);
    assert(r.levels[31] < r.levels[32]);
    for (int i = 0; i < REMOTE_CHANNELS; ++i) {
        assert(r.levels[i] >= 0 && r.levels[i] <= 1);
    }
}

static void test_disconnect(void)
{
    start();
    remote_disconnect(&r, 50);
    float before = r.levels[0];
    remote_levels(&r, sample, 51);
    remote_tick(&r, 70);
    assert(r.levels[0] < before);
    remote_snapshot(&r, &r.state, 70);
    remote_tick(&r, 80);
    assert(r.levels[0] < before);
}

int main(void)
{
    test_dropout();
    test_motion();
    test_disconnect();
}
