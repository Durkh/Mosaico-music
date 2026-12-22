#include "levels.h"

#include <math.h>
#include <string.h>

enum {
    HOLD_MS = 250,
    ATTACK_MS = 25,
    RELEASE_MS = 160,
    PEAK_MS = 400,
    NEEDLE_MS = 65, // 1 - exp(-300/65) is approximately 99%.
};

static void animate(remote_t *r, uint64_t elapsed)
{
    float dt = (float)elapsed;
    float attack = expf(-dt / ATTACK_MS);
    float release = expf(-dt / RELEASE_MS);
    float peak = expf(-dt / PEAK_MS);
    float needle = expf(-dt / NEEDLE_MS);
    for (int i = 0; i < REMOTE_CHANNELS; ++i) {
        float target = r->targets[i] / (float)UINT8_MAX;
        float current = r->levels[i];
        float weight = i >= REMOTE_BANDS ? needle : (target > current ? attack : release);
        float next = target + (current - target) * weight;
        r->levels[i] = fminf(1, fmaxf(0, next));
        if (i < REMOTE_BANDS) {
            r->peaks[i] = fmaxf(r->levels[i], r->peaks[i] * peak);
        }
    }
}

void advance_levels(remote_t *r, uint64_t ms)
{
    if (ms <= r->meter_ms) {
        return;
    }
    uint64_t elapsed = ms - r->meter_ms;
    uint64_t age = r->meter_ms - r->sample_ms;
    uint64_t remaining = age < HOLD_MS ? HOLD_MS - age : 0;
    if (elapsed > remaining) {
        if (remaining) {
            animate(r, remaining);
        }
        memset(r->targets, 0, sizeof(r->targets));
        elapsed -= remaining;
    }
    animate(r, elapsed);
    r->meter_ms = ms;
}

void remote_levels(remote_t *r, const uint8_t levels[REMOTE_CHANNELS], uint64_t ms)
{
    if (!r->connected || !r->state.audio_available || ms < r->meter_ms) {
        return;
    }
    advance_levels(r, ms);
    memcpy(r->targets, levels, sizeof(r->targets));
    r->sample_ms = ms;
}
