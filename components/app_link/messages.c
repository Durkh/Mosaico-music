#include "internal.h"
#include "cJSON.h"
#include "mbedtls/base64.h"
#include "psa/crypto.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static cJSON *field(cJSON *obj, const char *name)
{
    return cJSON_GetObjectItemCaseSensitive(obj, name);
}

static const char *str(cJSON *obj, const char *name)
{
    return cJSON_GetStringValue(field(obj, name));
}

static int64_t number(cJSON *obj, const char *name)
{
    double n = cJSON_GetNumberValue(field(obj, name));
    return n >= 0 && n < 9007199254740992. && n == (int64_t)n ? (int64_t)n : -1;
}

bool valid_hex(const char *text)
{
    return text && strlen(text) == 64 && strspn(text, "0123456789abcdef") == 64;
}

static bool welcome(session_t *s, cJSON *obj)
{
    const char *session = str(obj, "session"), *key = str(obj, "key_hex");
    if (!session || !*session || strspn(session, "0123456789") != strlen(session) ||
            !valid_hex(key)) {
        return false;
    }
    errno = 0;
    s->audio.session = strtoull(session, NULL, 10);
    if (errno) {
        return false;
    }
    for (int i = 0; i < 32; ++i) {
        char byte[] = {key[i * 2], key[i * 2 + 1], 0};
        s->audio.key[i] = strtoul(byte, NULL, 16);
    }
    if (!s->saved.pin[0]) {
        const char *token = str(obj, "token");
        if (!valid_hex(token)) {
            return false;
        }
        strcpy(s->saved.pin, s->pin);
        strcpy(s->saved.token, token);
        if (nvs_set_blob(s->nvs, "pair", &s->saved, sizeof(s->saved)) != ESP_OK ||
                nvs_commit(s->nvs) != ESP_OK) {
            return false;
        }
    }
    s->active = true;
    return true;
}

static const char *action_name(action_t a)
{
    switch (a) {
    case ACTION_NEXT: return "next";
    case ACTION_PREVIOUS: return "previous";
    case ACTION_PLAY_PAUSE: return "play_pause";
    default: return NULL;
    }
}

char *command(const remote_t *r, action_t a, unsigned id)
{
    cJSON *obj = cJSON_CreateObject();
    char *result = NULL;
    if (obj && action_name(a) && remote_enabled(r, a) &&
            cJSON_AddStringToObject(obj, "type", "command") &&
            cJSON_AddNumberToObject(obj, "id", id) &&
            cJSON_AddNumberToObject(obj, "generation", r->state.generation) &&
            cJSON_AddStringToObject(obj, "track", r->state.track) &&
            cJSON_AddStringToObject(obj, "action", action_name(a))) {
        result = cJSON_PrintUnformatted(obj);
    }
    cJSON_Delete(obj);
    return result;
}

static void label(char *dst, const char *src)
{
    if (!src) {
        return;
    }
    size_t n = strnlen(src, REMOTE_TEXT_BYTES - 1);
    while (n && (src[n] & 0xc0) == 0x80) {
        n--;
    }
    memcpy(dst, src, n);
}

static bool snapshot(session_t *s, cJSON *obj)
{
    const char *track = str(obj, "track"), *status = str(obj, "status"), *rgb = str(obj, "rgb");
    int64_t generation = number(obj, "generation");
    if (!track || strlen(track) >= REMOTE_TEXT_BYTES || !status || generation < 0) {
        return false;
    }
    remote_snapshot_t *p = calloc(1, sizeof(*p));
    if (!p) {
        return false;
    }
    p->generation = generation;
    strcpy(p->track, track);
    label(p->player, str(obj, "player"));
    label(p->title, str(obj, "title"));
    label(p->artist, str(obj, "artist"));
    label(p->album, str(obj, "album"));
    p->position_ms = number(obj, "position_ms");
    p->duration_ms = number(obj, "duration_ms");
    p->status = !strcmp(status, "playing") ? STATUS_PLAYING :
                !strcmp(status, "paused") ? STATUS_PAUSED : STATUS_STOPPED;
    p->audio_available = cJSON_IsTrue(field(obj, "audio_available"));
    p->rgb = rgb && *rgb == '#' && strlen(rgb) == 7 ? strtoul(rgb + 1, NULL, 16) : 0x8800ff;
    cJSON *item;
    cJSON_ArrayForEach(item, field(obj, "actions")) {
        for (int a = ACTION_PREVIOUS; a <= ACTION_NEXT; a <<= 1) {
            if (cJSON_IsString(item) && !strcmp(item->valuestring, action_name(a))) {
                p->actions |= a;
            }
        }
    }
    if (s->cover.generation != p->generation || strcmp(track, s->cover.track)) {
        free(s->jpeg);
        s->jpeg = NULL;
        s->cover.used = 0;
        s->cover.generation = generation;
        strcpy(s->cover.track, track);
    }
    s->snapshot = true;
    return publish(&(link_event_t) {
        .kind = LINK_SNAPSHOT, .snapshot = p
    });
}

static bool art(session_t *s, cJSON *obj)
{
    const char *data = str(obj, "data"), *track = str(obj, "track");
    int64_t offset = number(obj, "offset"), total = number(obj, "total");
    size_t n = 0;
    if (!s->snapshot || !data || !track || offset < 0 || total < 0 || total > 131072 ||
            mbedtls_base64_decode(NULL, 0, &n, (const uint8_t *)data, strlen(data)) !=
            PSA_ERROR_BUFFER_TOO_SMALL ||
            !cover_accept(&s->cover, number(obj, "generation"), track, offset, total, n)) {
        return true;
    }
    if (!offset) {
        free(s->jpeg);
        s->jpeg = malloc(total);
    }
    if (!s->jpeg || mbedtls_base64_decode(s->jpeg + offset, n, &n, (const uint8_t *)data, strlen(data))) {
        free(s->jpeg);
        s->jpeg = NULL;
        s->cover.used = 0;
    } else if (s->cover.used == total) {
        uint8_t *bytes = s->jpeg;
        s->jpeg = NULL;
        return publish(&(link_event_t) {
            .kind = LINK_ART, .jpeg = bytes, .size = total
        });
    }
    return true;
}

bool message(session_t *s, const char *json)
{
    cJSON *obj = cJSON_ParseWithOpts(json, NULL, true);
    const char *type = str(obj, "type");
    bool ok = false;
    if (s->hello && type) {
        if (!s->active) {
            ok = !strcmp(type, "welcome") && welcome(s, obj);
        } else if (!strcmp(type, "snapshot")) {
            ok = snapshot(s, obj);
        } else if (!strcmp(type, "art")) {
            ok = art(s, obj);
        } else if (!strcmp(type, "ack")) {
            ok = true;
        }
    }
    cJSON_Delete(obj);
    return ok;
}
