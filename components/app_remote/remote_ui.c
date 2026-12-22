#include "remote_ui.h"
#include "views.h"
#define GSP_BUNDLE_ENABLE_RAW_IDS 1
#include "bundle_gsp.h"
#include <stdlib.h>
#include <time.h>
#include <stdatomic.h>

typedef struct {
    uint16_t *pixels;
    atomic_bool busy;
} frame_t;

typedef struct {
    remote_t model;
    frame_t frames[2];
    void *timer;
    remote_poll_fn poll;
    remote_send_fn send;
    remote_setup_fn setup;
    bool pressed, consumed, moved;
    unsigned revision;
    touch_t down;
} panel_t;
static panel_t panel;

static uint64_t now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void pointer(esp_gsp_handle_t ui, int32_t x, int32_t y, bool pressed, void *ctx)
{
    if (!pressed && !panel.pressed) {
        return;
    }
    touch_t e = {pressed ? (panel.pressed ? TOUCH_MOVE : TOUCH_DOWN) : TOUCH_UP, x, y, now()};
    panel.pressed = pressed;
    if (e.phase == TOUCH_DOWN) {
        panel.down = e;
        panel.consumed = panel.moved = false;
        panel.revision = views_revision();
    }
    if (panel.consumed || panel.revision != views_revision()) {
        return;
    }
    if (abs(panel.down.x - x) >= 14 || abs(panel.down.y - y) >= 14) {
        panel.moved = true;
    }
    if (views_modal()) {
        if (!pressed && panel.setup && !panel.moved) {
            panel.setup(x, y);
        }
        return;
    }
    action_t action = remote_touch(&panel.model, e);
    if (action && panel.send) {
        panel.send(&panel.model, action);
    }
}

static void release(void *ctx)
{
    frame_t *frame = ctx;
    atomic_store(&frame->busy, false);
}

static void refresh(esp_gsp_handle_t ui, void *ctx)
{
    uint64_t ms = now();
    remote_t *r = &panel.model;
    if (panel.pressed && !panel.consumed && !panel.moved && panel.revision == views_revision() &&
            ms - panel.down.ms >= 2000 && panel.setup) {
        panel.consumed = true;
        remote_touch(r, (touch_t) {
            .phase = TOUCH_CANCEL, .ms = ms
        });
        panel.setup(-1, -1);
    }
    if (panel.poll) {
        panel.poll(r, ms);
    }
    remote_tick(r, ms);
    for (int i = 0; i < 2; i++) {
        frame_t *f = &panel.frames[i];
        if (atomic_exchange(&f->busy, true)) {
            continue;
        }
        views_frame(f->pixels);
        remote_render(r, ms);
        if (esp_gsp_canvas_push(ui, GSP_REMOTE_BIND_FRAME, f->pixels, 960, release, f) !=
                ESP_GSP_OK) {
            release(f);
        }
        break;
    }
}

void remote_ui_stop(esp_gsp_handle_t ui)
{
    if (panel.timer) {
        esp_gsp_timer_delete(ui, panel.timer);
        esp_gsp_canvas_stop(ui, GSP_REMOTE_BIND_FRAME);
        esp_gsp_set_pointer_observer(ui, NULL, NULL);
    }
    for (int i = 0; i < 2; i++) {
        free(panel.frames[i].pixels);
    }
    views_stop();
    panel = (panel_t) {
        0
    };
}

esp_gsp_err_t remote_ui_start(esp_gsp_handle_t ui, remote_poll_fn poll, remote_send_fn send,
                              remote_setup_fn setup)
{
    remote_init(&panel.model);
    panel.poll = poll;
    panel.send = send;
    panel.setup = setup;
    esp_gsp_err_t err = ESP_GSP_ERR_NO_MEM;
    for (int i = 0; i < 2; i++) {
        panel.frames[i].pixels = malloc(480 * 480 * 2);
        if (!panel.frames[i].pixels) {
            goto fail;
        }
    }
    if (!views_start()) {
        goto fail;
    }
    err = esp_gsp_set_pointer_observer(ui, pointer, NULL);
    if (err != ESP_GSP_OK) {
        goto fail;
    }
    enum { TARGET_FPS = 60 };
    panel.timer = esp_gsp_timer_create(ui, 1000 / TARGET_FPS, refresh, NULL);
    if (panel.timer) {
        return ESP_GSP_OK;
    }
    esp_gsp_set_pointer_observer(ui, NULL, NULL);
    err = ESP_GSP_ERR_NO_MEM;
fail:
    remote_ui_stop(ui);
    return err;
}
