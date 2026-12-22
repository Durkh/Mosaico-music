// Single timeline per shared library. Python owns transport and the simulated clock.
#include "app_remote.h"
#include <assert.h>
#include <string.h>

static remote_t model;

void start(void)
{
    remote_init(&model);
}

void snapshot(const char *title, const char *track, int generation, int next, int audio, int ms)
{
    remote_snapshot_t state = {
        .generation = generation,
        .actions = next ? ACTION_NEXT : ACTION_NONE,
        .audio_available = audio,
        .status = STATUS_PLAYING,
    };
    assert(strlen(title) < sizeof(state.title) && strlen(track) < sizeof(state.track));
    strcpy(state.title, title);
    strcpy(state.track, track);
    remote_snapshot(&model, &state, ms);
}

const char *title(void)
{
    return model.state.title;
}

int matches(int generation, const char *track)
{
    return model.state.generation == generation && !strcmp(track, model.state.track);
}

int gesture(int from, int to, int ms)
{
    assert(remote_touch(&model, (touch_t) {
        TOUCH_DOWN, from, 240, ms
    }) == ACTION_NONE);
    return remote_touch(&model, (touch_t) {
        TOUCH_UP, to, 240, ms + 30
    });
}

void sample(const uint8_t *data, int ms)
{
    remote_levels(&model, data, ms);
}

int meter(int ms)
{
    remote_tick(&model, ms);
    return model.levels[0] * 255;
}

void offline(int ms)
{
    remote_disconnect(&model, ms);
}
