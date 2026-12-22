#pragma once
#include <stddef.h>
#include "app_config.h"
#include "app_remote.h"

typedef enum {
    LINK_SNAPSHOT, LINK_LEVELS, LINK_ART, LINK_PIN, LINK_DISCONNECT, LINK_STATUS
} link_kind_t;

typedef struct {
    link_kind_t kind;
    remote_snapshot_t *snapshot;
    uint8_t levels[REMOTE_CHANNELS];
    uint8_t *jpeg;
    size_t size;
    char text[80];
} link_event_t;

// Start once with valid shared configuration. UI calls are nonblocking after startup.
esp_err_t link_start(const app_config_wifi_t *wifi);
// Each successful poll transfers ownership. Release exactly once on any task.
bool link_poll(link_event_t *out);
void link_release(link_event_t *event);
// True means queued for the current connection.
bool link_send(const remote_t *remote, action_t action);
bool link_approve(const char *fingerprint);
void link_forget(void);
// Only when startup failed. Clears the local token without a network task.
esp_err_t link_forget_offline(void);
// Empty string restores discovery.
void link_address(const char *ip);
