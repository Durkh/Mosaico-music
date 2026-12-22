#pragma once
#include "app_remote.h"

typedef struct {
    int font_px, width, length, offset;
    bool scroll;
} layout_t;
layout_t dial_layout(const char *text, uint64_t elapsed);
bool views_start(void);
void views_stop(void);
void views_frame(uint16_t *pixels);
bool views_modal(void);
void remote_render(remote_t *r, uint64_t ms);
unsigned views_revision(void);
