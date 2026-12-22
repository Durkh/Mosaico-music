#include "setup.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    setup_t s = {0};
    assert(setup_press(&s, 380, 430) == SETUP_NONE);
    setup_press(&s, -1, -1);
    assert(s.page == PAGE_MENU);
    setup_press(&s, 120, 420);
    assert(s.page == PAGE_ADDRESS);
    assert(setup_press(&s, 355, 420) == SETUP_CONNECT);
    assert(!s.ip[0]);
    s.page = PAGE_ADDRESS;
    setup_press(&s, 120, 150);
    assert(strcmp(s.ip, "1") == 0);
    assert(setup_press(&s, 350, 420) == SETUP_NONE);
    setup_press(&s, 360, 350);
    assert(!s.ip[0]);
    strcpy(s.ip, "192.168.1.256");
    assert(setup_press(&s, 350, 420) == SETUP_NONE);
    strcpy(s.ip, "192.168.1.42");
    assert(setup_press(&s, 350, 420) == SETUP_CONNECT);
    assert(!strcmp(s.ip, "192.168.1.42"));
    s.page = PAGE_MENU;
    assert(setup_press(&s, 340, 420) == SETUP_NONE);
    assert(s.page == PAGE_FORGET);
    assert(setup_press(&s, 340, 420) == SETUP_FORGET);
    s.page = PAGE_PIN;
    assert(setup_press(&s, 300, 300) == SETUP_NONE);
    assert(setup_press(&s, 340, 420) == SETUP_APPROVE);
    assert(setup_press(&s, 340, 420) == SETUP_NONE);
}
