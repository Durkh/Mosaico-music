#pragma once
#include "app_link.h"
#include "packet.h"
#include "nvs.h"

typedef struct {
    char pin[65], token[65];
} pairing_t;

typedef struct {
    nvs_handle_t nvs;
    pairing_t saved;
    char pin[65];
    bool hello, active, snapshot;
    audio_session_t audio;
    cover_t cover;
    uint8_t *jpeg;
} session_t;

bool publish(link_event_t *e);
bool message(session_t *s, const char *json);
char *command(const remote_t *remote, action_t action, unsigned id);
bool valid_hex(const char *text);
