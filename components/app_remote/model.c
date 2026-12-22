#include "app_remote.h"
#include "levels.h"

#include <stdlib.h>
#include <string.h>

enum { OVERLAY_MS = 3500, TAP_SLOP = 14, SWIPE_DISTANCE = 60 };

void remote_init(remote_t *r)
{
    memset(r, 0, sizeof(*r));
    r->position_ms = r->state.position_ms = r->state.duration_ms = -1;
}

void remote_tick(remote_t *r, uint64_t ms)
{
    advance_levels(r, ms);
    if (r->overlay && ms >= r->activity_ms && ms - r->activity_ms >= OVERLAY_MS) {
        r->overlay = false;
        r->tracking = false;
    }
    if (!r->connected || r->state.position_ms < 0) {
        return;
    }
    int64_t base = r->state.position_ms;
    int64_t limit = r->state.duration_ms > 0 ? r->state.duration_ms : INT64_MAX;
    uint64_t elapsed = r->state.status == STATUS_PLAYING && ms > r->snapshot_ms
                       ? ms - r->snapshot_ms : 0;
    r->position_ms = base >= limit || elapsed >= (uint64_t)(limit - base)
                     ? limit : base + (int64_t)elapsed;
}

void remote_snapshot(remote_t *r, const remote_snapshot_t *s, uint64_t ms)
{
    if (r->state.generation != s->generation || strcmp(r->state.track, s->track)) {
        r->tracking = false;
    }
    if (!s->audio_available) {
        advance_levels(r, ms);
        memset(r->targets, 0, sizeof(r->targets));
    }
    r->state = *s;
    r->snapshot_ms = ms;
    r->connected = true;
    r->position_ms = s->position_ms;
    r->show_progress = s->position_ms >= 0 && s->duration_ms > 0;
    remote_tick(r, ms);
}

void remote_disconnect(remote_t *r, uint64_t ms)
{
    remote_tick(r, ms);
    r->connected = false;
    memset(r->targets, 0, sizeof(r->targets));
    r->tracking = false;
}

bool remote_enabled(const remote_t *r, action_t action)
{
    return r->connected && (r->state.actions & action) != 0;
}

static action_t button_at(touch_t event)
{
    static const action_t buttons[] = { ACTION_PREVIOUS, ACTION_PLAY_PAUSE, ACTION_NEXT };
    int dy = event.y - REMOTE_BUTTON_Y;
    for (unsigned i = 0; i < sizeof(buttons) / sizeof(buttons[0]); ++i) {
        int dx = event.x - ((int)i + 1) * REMOTE_BUTTON_STEP;
        if (dx * dx + dy * dy <= REMOTE_BUTTON_RADIUS * REMOTE_BUTTON_RADIUS) {
            return buttons[i];
        }
    }
    return ACTION_NONE;
}

action_t remote_touch(remote_t *r, touch_t event)
{
    remote_tick(r, event.ms);
    if (event.phase == TOUCH_DOWN) {
        r->tracking = true;
        r->down = event;
        r->moved = false;
        r->activity_ms = event.ms;
        return ACTION_NONE;
    }
    if (!r->tracking || event.phase == TOUCH_CANCEL) {
        r->tracking = false;
        return ACTION_NONE;
    }
    int dx = event.x - r->down.x;
    int dy = event.y - r->down.y;
    r->moved |= abs(dx) > TAP_SLOP || abs(dy) > TAP_SLOP;
    if (event.phase != TOUCH_UP) {
        return ACTION_NONE;
    }
    r->tracking = false;
    r->activity_ms = event.ms;
    if (abs(dx) >= SWIPE_DISTANCE && abs(dx) > abs(dy)) {
        int step = dx < 0 ? 1 : MODE_COUNT - 1;
        r->mode = (r->mode + step) % MODE_COUNT;
        r->overlay = false;
    } else if (!r->moved) {
        if (!r->overlay) {
            r->overlay = true;
        } else {
            action_t action = button_at(event);
            if (action == ACTION_NONE) {
                r->overlay = false;
            } else if (action == button_at(r->down) && remote_enabled(r, action)) {
                return action;
            }
        }
    }
    return ACTION_NONE;
}
