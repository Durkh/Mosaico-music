// SPDX-License-Identifier: Apache-2.0
#include "controller.h"
#include "app_link.h"
#include "remote_ui.h"
#include "setup.h"
#include "esp_heap_caps.h"
#include "esp_jpeg_dec.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <string.h>

enum { SIDE = 480, FINGERPRINT_HALF = 32, MAX_EVENTS = 8 };
typedef struct {
    uint32_t revision;
    link_event_t event;
} decode_job_t;
typedef struct {
    uint32_t revision;
    uint16_t *pixels;
} cover_t;

// UI callback state lives for the application lifetime. Only the two
// queues are shared with the decoder, which takes ownership of each job.
static struct {
    setup_t setup;
    char pin[65], status[80];
    bool online, started;
    QueueHandle_t jobs, covers;
    uint32_t revision;
} app;

static uint16_t *decode(link_event_t *e)
{
    jpeg_dec_config_t cfg = DEFAULT_JPEG_DEC_CONFIG();
    cfg.output_type = JPEG_PIXEL_FORMAT_RGB565_LE;
    jpeg_dec_handle_t decoder = NULL;
    if (jpeg_dec_open(&cfg, &decoder) != JPEG_ERR_OK) {
        return NULL;
    }
    jpeg_dec_io_t io = {.inbuf = e->jpeg, .inbuf_len = e->size};
    jpeg_dec_header_info_t info = {0};
    const int bytes = SIDE * SIDE * sizeof(uint16_t);
    int needed = 0;
    if (jpeg_dec_parse_header(decoder, &io, &info) == JPEG_ERR_OK &&
            info.width == SIDE && info.height == SIDE &&
            jpeg_dec_get_outbuf_len(decoder, &needed) == JPEG_ERR_OK && needed == bytes) {
        io.outbuf = heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (io.outbuf && jpeg_dec_process(decoder, &io) != JPEG_ERR_OK) {
            free(io.outbuf);
            io.outbuf = NULL;
        }
    }
    jpeg_dec_close(decoder);
    return (uint16_t *)io.outbuf;
}

static void decode_task(void *unused)
{
    decode_job_t job;
    for (;;) {
        if (xQueueReceive(app.jobs, &job, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        cover_t cover = {job.revision, decode(&job.event)};
        link_release(&job.event);
        if (xQueueSend(app.covers, &cover, portMAX_DELAY) != pdTRUE) {
            free(cover.pixels);
        }
    }
}

static void draw_setup(void)
{
    char first[33] = {0};
    switch (app.setup.page) {
    case PAGE_MENU:
        remote_setup("Connection", "Hold to close", "Address          Forget", false);
        break;
    case PAGE_ADDRESS:
        remote_setup(app.setup.invalid ? "Invalid IPv4" : "Computer IPv4",
                     app.setup.ip[0] ? app.setup.ip : "Automatic",
                     "Cancel          Connect", true);
        break;
    case PAGE_PIN:
        memcpy(first, app.pin, FINGERPRINT_HALF);
        remote_setup(first, app.pin + FINGERPRINT_HALF, "Cancel     Pin matches", false);
        break;
    case PAGE_FORGET:
        remote_setup("Forget computer?", "Revoke on Linux too", "Cancel          Forget", false);
        break;
    case PAGE_WAIT:
        remote_setup("Music remote", app.status, "Settings          Close", false);
        break;
    case PAGE_CLOSED:
        remote_setup(NULL, NULL, NULL, false);
        break;
    }
}

static void setup_touch(int x, int y)
{
    setup_action_t action = setup_press(&app.setup, x, y);
    if (!app.started) {
        if (action == SETUP_FORGET) {
            strlcpy(app.status, link_forget_offline() == ESP_OK ? "Computer forgotten" : "Forget failed",
                    sizeof(app.status));
        } else if (app.setup.page == PAGE_ADDRESS || app.setup.page == PAGE_CLOSED) {
            app.setup.page = PAGE_WAIT;
            strlcpy(app.status, "Check Wi-Fi in Vibe Mode", sizeof(app.status));
        }
        draw_setup();
        return;
    }
    switch (action) {
    case SETUP_CONNECT:
        link_address(app.setup.ip);
        strlcpy(app.status, "Finding computer", sizeof(app.status));
        break;
    case SETUP_APPROVE:
        strlcpy(app.status, link_approve(app.pin) ? "Confirm on Linux" : "Request expired",
                sizeof(app.status));
        app.pin[0] = 0;
        break;
    case SETUP_FORGET:
        link_forget();
        app.pin[0] = 0;
        strlcpy(app.status, "Finding computer", sizeof(app.status));
        break;
    default:
        if (app.setup.page == PAGE_CLOSED && app.pin[0]) {
            app.setup.page = PAGE_PIN;
        }
        break;
    }
    draw_setup();
}

static void send_action(const remote_t *r, action_t action)
{
    if (app.online && !link_send(r, action)) {
        ESP_LOGW("remote", "Command queue unavailable");
    }
}

static void on_event(remote_t *r, link_event_t *e, uint64_t ms)
{
    switch (e->kind) {
    case LINK_SNAPSHOT:
        if (r->state.generation != e->snapshot->generation ||
                strcmp(r->state.track, e->snapshot->track)) {
            app.revision++;
            remote_art(NULL);
        }
        remote_snapshot(r, e->snapshot, ms);
        app.online = true;
        app.pin[0] = 0;
        if (app.setup.page == PAGE_WAIT || app.setup.page == PAGE_PIN) {
            app.setup.page = PAGE_CLOSED;
            draw_setup();
        }
        break;
    case LINK_LEVELS:
        remote_levels(r, e->levels, ms);
        break;
    case LINK_ART:
        if (app.jobs && app.online) {
            decode_job_t next = {++app.revision, *e}, stale;
            if (xQueueReceive(app.jobs, &stale, 0) == pdTRUE) {
                link_release(&stale.event);
            }
            if (xQueueSend(app.jobs, &next, 0) == pdTRUE) {
                return;
            }
        }
        break;
    case LINK_PIN:
        if (strlen(e->text) != 64) {
            break;
        }
        strlcpy(app.pin, e->text, sizeof(app.pin));
        if (app.setup.page == PAGE_WAIT || app.setup.page == PAGE_CLOSED ||
                app.setup.page == PAGE_PIN) {
            app.setup.page = PAGE_PIN;
            draw_setup();
        }
        break;
    case LINK_DISCONNECT:
        app.online = false;
        app.revision++;
        app.pin[0] = 0;
        remote_disconnect(r, ms);
        if (app.setup.page == PAGE_PIN) {
            app.setup.page = PAGE_WAIT;
        }
        strlcpy(app.status, "Reconnecting", sizeof(app.status));
        draw_setup();
        break;
    case LINK_STATUS:
        strlcpy(app.status, e->text, sizeof(app.status));
        if (app.setup.page == PAGE_WAIT) {
            draw_setup();
        }
        break;
    }
    link_release(e);
}

static void poll_ui(remote_t *r, uint64_t ms)
{
    static bool initial = true;
    if (initial) {
        initial = false;
        draw_setup();
    }
    if (!app.started) {
        return;
    }
    link_event_t event;
    for (int i = 0; i < MAX_EVENTS && link_poll(&event); i++) {
        on_event(r, &event, ms);
    }
    cover_t cover;
    if (app.covers && xQueueReceive(app.covers, &cover, 0) == pdTRUE) {
        if (app.online && cover.revision == app.revision) {
            remote_art(cover.pixels);
        }
        free(cover.pixels);
    }
}

esp_err_t controller_connect(const app_config_wifi_t *wifi)
{
    return link_start(wifi);
}

esp_err_t controller_start(esp_gsp_handle_t ui, esp_err_t network)
{
    app.setup.page = PAGE_WAIT;
    app.started = network == ESP_OK;
    strlcpy(app.status, app.started ? "Finding computer" : "Check Wi-Fi in Vibe Mode", sizeof(app.status));
    if (app.started) {
        app.jobs = xQueueCreate(1, sizeof(decode_job_t));
        app.covers = xQueueCreate(1, sizeof(cover_t));
        if (!app.jobs || !app.covers ||
                xTaskCreate(decode_task, "cover", 8192, NULL, 3, NULL) != pdPASS) {
            if (app.jobs) {
                vQueueDelete(app.jobs);
            }
            if (app.covers) {
                vQueueDelete(app.covers);
            }
            app.jobs = app.covers = NULL;
            ESP_LOGW("remote", "Artwork disabled due to low memory");
        }
    }
    esp_gsp_err_t err = remote_ui_start(ui, poll_ui, send_action, setup_touch);
    return err == ESP_GSP_OK ? ESP_OK : ESP_FAIL;
}
