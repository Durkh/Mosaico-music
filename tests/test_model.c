#include "app_remote.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>

static remote_t r;
static const remote_snapshot_t playing = {
    .title = "Song", .status = STATUS_PLAYING, .position_ms = 200,
    .duration_ms = 5000, .actions = ACTION_PLAY_PAUSE | ACTION_NEXT
};

static action_t drag(int start, int end, uint64_t ms)
{
    assert(remote_touch(&r, (touch_t) {
        TOUCH_DOWN, start, 240, ms
    }) == ACTION_NONE);
    return remote_touch(&r, (touch_t) {
        TOUCH_UP, end, 240, ms
    });
}

static bool overlay_at(uint64_t ms)
{
    remote_init(&r);
    assert(drag(240, 240, 0) == ACTION_NONE);
    remote_tick(&r, ms);
    return r.overlay;
}

static void test_gestures(void)
{
    assert(!overlay_at(3500) && overlay_at(3499));
    remote_init(&r);
    assert(r.mode == MODE_NOW_PLAYING);
    assert(drag(360, 120, 1) == ACTION_NONE && r.mode == MODE_SPECTRUM);
    remote_snapshot(&r, &playing, 2);
    assert(drag(360, 120, 3) == ACTION_NONE && r.mode == MODE_VU);
    assert(drag(360, 120, 4) == ACTION_NONE && r.mode == MODE_NOW_PLAYING);
    assert(drag(120, 360, 5) == ACTION_NONE && r.mode == MODE_VU && !r.overlay);
    remote_touch(&r, (touch_t) {
        TOUCH_DOWN, 240, 240, 6
    });
    remote_touch(&r, (touch_t) {
        TOUCH_MOVE, 400, 240, 7
    });
    assert(remote_touch(&r, (touch_t) {
        TOUCH_UP, 240, 240, 8
    }) == ACTION_NONE && !r.overlay);
    assert(drag(240, 240, 10) == ACTION_NONE && r.overlay);
    assert(drag(120, 120, 20) == ACTION_NONE && r.overlay);
    assert(drag(240, 240, 3000) == ACTION_PLAY_PAUSE && r.state.status == STATUS_PLAYING);
    remote_tick(&r, 6499);
    assert(r.overlay);
    remote_tick(&r, 6500);
    assert(!r.overlay);
    assert(drag(10, 10, 6600) == ACTION_NONE && r.overlay);
    assert(drag(10, 10, 6700) == ACTION_NONE && !r.overlay);
}

static void test_clock(void)
{
    remote_init(&r);
    remote_snapshot(&r, &playing, 100);
    remote_tick(&r, 400);
    assert(r.position_ms == 500 && r.show_progress);
    remote_disconnect(&r, 500);
    remote_tick(&r, 2000);
    assert(!r.connected && r.position_ms == 600 && !remote_enabled(&r, ACTION_NEXT));
    remote_snapshot_t s = playing;
    s.status = STATUS_PAUSED;
    s.position_ms = 20;
    remote_snapshot(&r, &s, 2200);
    remote_tick(&r, 2300);
    assert(r.connected && r.position_ms == 20);
    remote_snapshot(&r, &playing, 2400);
    remote_tick(&r, 8000);
    assert(r.position_ms == 5000);
    s.position_ms = -1;
    remote_snapshot(&r, &s, 8100);
    assert(!r.show_progress && r.position_ms == -1);
    s.position_ms = 42;
    s.duration_ms = -1;
    remote_snapshot(&r, &s, 8200);
    assert(!r.show_progress && r.position_ms == 42);
}

int main(void)
{
    test_gestures();
    test_clock();
}
