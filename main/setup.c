// SPDX-License-Identifier: Apache-2.0
#include "setup.h"
#include <string.h>

static bool valid_address(const char *p)
{
    if (!*p) {
        return true;    // Use automatic discovery.
    }
    for (int i = 0; i < 4; i++) {
        const char *start = p;
        unsigned value = 0;
        while (*p >= '0' && *p <= '9') {
            value = value * 10 + (*p++ - '0');
            if (value > 255) {
                return false;
            }
        }
        if (p == start || (p - start > 1 && *start == '0')) {
            return false;
        }
        if (i == 0 && (value == 0 || value >= 224 || value == 127)) {
            return false;
        }
        if (i < 3 && *p++ != '.') {
            return false;
        }
    }
    return *p == 0;
}

setup_action_t setup_press(setup_t *s, int x, int y)
{
    if (x < 0 && y < 0) {
        s->page = s->page == PAGE_MENU ? PAGE_CLOSED : PAGE_MENU;
    } else if (s->page == PAGE_ADDRESS && x >= 90 && x < 390 && y >= 144 && y < 384) {
        char key = "123456789.0<"[(y - 144) / 60 * 3 + (x - 90) / 100];
        size_t len = strlen(s->ip);
        if (key == '<') {
            if (len) {
                s->ip[len - 1] = 0;
            }
        } else if (len + 1 < sizeof(s->ip)) {
            s->ip[len] = key;
            s->ip[len + 1] = 0;
        }
        s->invalid = false;
    } else if (y >= 394 && y < 462 && x >= 35 && x < 445 && (x < 218 || x > 262)) {
        bool right = x > 240;
        switch (s->page) {
        case PAGE_MENU:
            s->page = right ? PAGE_FORGET : PAGE_ADDRESS;
            s->invalid = false;
            break;
        case PAGE_ADDRESS:
            if (right && !valid_address(s->ip)) {
                s->invalid = true;
                break;
            }
            s->page = right ? PAGE_WAIT : PAGE_CLOSED;
            if (right) {
                return SETUP_CONNECT;
            }
            break;
        case PAGE_FORGET:
            s->page = right ? PAGE_WAIT : PAGE_CLOSED;
            if (right) {
                return SETUP_FORGET;
            }
            break;
        case PAGE_PIN:
            s->page = right ? PAGE_WAIT : PAGE_MENU;
            if (right) {
                return SETUP_APPROVE;
            }
            break;
        case PAGE_WAIT:
            s->page = right ? PAGE_CLOSED : PAGE_MENU;
            break;
        default:
            break;
        }
    }
    return SETUP_NONE;
}
