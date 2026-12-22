#pragma once
#include "app_remote.h"
#include "esp_gsp.h"

typedef void (*remote_poll_fn)(remote_t *, uint64_t ms);
typedef void (*remote_send_fn)(const remote_t *, action_t);
typedef void (*remote_setup_fn)(int x, int y);
esp_gsp_err_t remote_ui_start(esp_gsp_handle_t ui, remote_poll_fn poll, remote_send_fn send,
                              remote_setup_fn setup);
void remote_art(const uint16_t *pixels);
void remote_setup(const char *line1, const char *line2, const char *line3, bool keypad);
void remote_ui_stop(esp_gsp_handle_t ui);
