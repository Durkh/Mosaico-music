#include "remote_ui.h"
#include "gsp_sim_bridge.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>

static int track;
static bool changed, toggle;
static uint16_t color(unsigned c)
{
    return ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31);
}

static void fixture(remote_t *r, uint64_t ms)
{
    static const char *titles[] = {"Afterglow", "Blue Hour", "Wild Coast"};
    static const char *albums[] = {"Distant Shores", "Midnight Radio", "Tidal Pool"};
    static const unsigned lighting[] = {0x961aff, 0x118aff, 0x20ecac};
    static const unsigned mountains[] = {0xde7161, 0xac4961, 0x803b59,
                                         0x492947, 0x281d36, 0x151326
                                        };
    if (!r->connected || changed) {
        remote_snapshot_t s = {.generation = r->state.generation + 1,
                               .status = STATUS_PLAYING,
                               .artist = "Pacific Lines",
                               .actions = 7,
                               .audio_available = true,
                               .duration_ms = 228000,
                               .position_ms = changed ? 0 : 82000,
                               .rgb = lighting[track]
                              };
        snprintf(s.track, sizeof s.track, "%d", track);
        snprintf(s.title, sizeof s.title, "%s", titles[track]);
        snprintf(s.album, sizeof s.album, "%s", albums[track]);
        remote_snapshot(r, &s, ms);
        changed = false;
        static uint16_t cover[480 * 480];
        for (int x = 0; x < 480; x++) {
            int edge[6];
            for (int k = 0; k < 6; k++)
                edge[k] = 190 + 32 * k + 39 * sin(x / 95. + k + track) + 12 * sin(x / 34. + k) +
                          3 * cos(x / 5.);
            for (int y = 0; y < 480; y++) {
                unsigned c =
                    ((69 + y * 186 / 320) << 16) | ((52 + y * 97 / 320) << 8) | (114 + y / 20);
                if ((x - 312) * (x - 312) + (y - 164) * (y - 164) < 87 * 87) {
                    c = 0xffe4ac;
                }
                for (int k = 0; k < 6; k++)
                    if (y > edge[k]) {
                        c = mountains[k];
                    }
                cover[y * 480 + x] = color(c);
            }
        }
        remote_art(cover);
    }
    if (toggle) {
        toggle = false;
        remote_snapshot_t s = r->state;
        s.status = s.status == STATUS_PLAYING ? STATUS_PAUSED : STATUS_PLAYING;
        s.position_ms = r->position_ms;
        remote_snapshot(r, &s, ms);
    }
    uint8_t levels[33] = {0};
    float t = ms % 60000 / 1000.f;
    if (r->state.status == STATUS_PLAYING) {
        for (int j = 0; j < 31; j++)
            levels[j] = 28 + (1 - j / 42.f) *
                        (120 + 62 * sinf(t * 6 + j * .4f) + 44 * sinf(t * 11 + j * .92f));
        for (int j = 31; j < 33; j++) {
            levels[j] = 158 + 46 * sinf(t * 6 + j * .5f) + 23 * sinf(t * 15 + j);
        }
    }
    remote_levels(r, levels, ms);
}

static void send_action(const remote_t *r, action_t a)
{
    if (a == ACTION_PLAY_PAUSE) {
        toggle = true;
    } else {
        track = (track + (a == ACTION_NEXT ? 1 : 2)) % 3;
        changed = true;
    }
}
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    return remote_ui_start(ui, fixture, send_action, NULL);
}
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    remote_ui_stop(ui);
}
