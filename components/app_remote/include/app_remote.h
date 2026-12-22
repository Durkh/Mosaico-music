#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { MODE_NOW_PLAYING, MODE_SPECTRUM, MODE_VU, MODE_COUNT } remote_mode_t;
typedef enum { STATUS_STOPPED, STATUS_PAUSED, STATUS_PLAYING } remote_status_t;
typedef enum { ACTION_NONE, ACTION_PREVIOUS = 1, ACTION_PLAY_PAUSE = 2, ACTION_NEXT = 4 } action_t;
typedef enum { TOUCH_DOWN, TOUCH_MOVE, TOUCH_UP, TOUCH_CANCEL } remote_phase_t;

typedef struct {
    remote_phase_t phase;
    int16_t x, y; // pixels, 0..479
    uint64_t ms;
} touch_t;

enum {
    REMOTE_TEXT_BYTES = 1024,
    REMOTE_BUTTON_Y = 240,
    REMOTE_BUTTON_STEP = 120,
    REMOTE_BUTTON_RADIUS = 48,
    REMOTE_BANDS = 31,
    REMOTE_CHANNELS = REMOTE_BANDS + 2
};

typedef struct {
    uint64_t generation;
    char track[REMOTE_TEXT_BYTES], player[REMOTE_TEXT_BYTES];
    char title[REMOTE_TEXT_BYTES], artist[REMOTE_TEXT_BYTES], album[REMOTE_TEXT_BYTES];
    remote_status_t status;
    uint8_t actions; // OR of ACTION_* flags
    int64_t position_ms, duration_ms; // -1 when unknown
    bool audio_available;
    uint32_t rgb; // 0xRRGGBB
} remote_snapshot_t;

typedef struct {
    remote_snapshot_t state;
    remote_mode_t mode;
    bool connected, overlay, show_progress;
    int64_t position_ms; // projected, -1 when unknown
    float levels[REMOTE_CHANNELS], peaks[REMOTE_BANDS]; // 0..1, bands then L/R

    // Private bookkeeping for caller-owned storage.
    uint64_t snapshot_ms, activity_ms;
    uint64_t meter_ms, sample_ms;
    uint8_t targets[REMOTE_CHANNELS];
    touch_t down;
    bool tracking, moved;
} remote_t;

// UI thread only. All times use one monotonic millisecond clock.
void remote_init(remote_t *r);
void remote_snapshot(remote_t *r, const remote_snapshot_t *s, uint64_t ms);
void remote_disconnect(remote_t *r, uint64_t ms);
void remote_tick(remote_t *r, uint64_t ms);
// Newest validated bands and stereo RMS, each 0..255, with local receipt time.
void remote_levels(remote_t *r, const uint8_t levels[REMOTE_CHANNELS], uint64_t ms);
bool remote_enabled(const remote_t *r, action_t action);
// Dispatch the returned action with the current generation and track.
action_t remote_touch(remote_t *r, touch_t event);

#ifdef __cplusplus
}
#endif
