// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>

typedef enum {
    PAGE_CLOSED, PAGE_WAIT, PAGE_PIN, PAGE_MENU, PAGE_ADDRESS, PAGE_FORGET
} setup_page_t;

typedef struct {
    setup_page_t page;
    char ip[16];
    bool invalid;
} setup_t;

typedef enum { SETUP_NONE, SETUP_CONNECT, SETUP_FORGET, SETUP_APPROVE } setup_action_t;

// UI thread only. Negative coordinates indicate a long press.
setup_action_t setup_press(setup_t *s, int x, int y);
