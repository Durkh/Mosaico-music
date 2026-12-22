#include "views.h"
#include <string.h>
#include <assert.h>

static void test_unicode(void)
{
    layout_t layout = dial_layout("Séduction à São Paulo • Москва 東京 très très longue", 0);
    assert(layout.font_px == 20 && layout.scroll && layout.width == 242);
    assert(dial_layout("Été", 0).font_px == 24);
    assert(dial_layout("office", 0).length == dial_layout("oﬃce", 0).length);
    assert(dial_layout("東京", 0).length == dial_layout("��", 0).length);
    assert(dial_layout("abcdefghijklmnopqrstuvwxyz012345", 2000).offset == 0);
    const char *s = "abcdefghijklmnopqrstuvwxyz012345";
    layout = dial_layout(s, 3000);
    assert(layout.offset == 24);
    int end = layout.length - 242;
    int arrival = 2000 + (end * 1000 + 23) / 24;
    assert(dial_layout(s, arrival).offset == end);
    assert(dial_layout(s, arrival + 1999).offset == end);
    assert(dial_layout(s, arrival + 3000).offset == end - 24);
    assert(dial_layout("Blue Hour", 3000).offset == 0);
    assert(dial_layout(s, 0).offset == 0);
}

static void test_frames(void)
{
    static uint16_t frame[480 * 480], saved[480 * 480];
    remote_t r = {.connected = true,
                  .state = {.title = "São Paulo • Москва • a very long title for scrolling",
                            .album = "Distant Shores",
                            .track = "A",
                            .rgb = 0x9900ff
                           },
                  .mode = MODE_VU
                 };
    assert(views_start());
    views_frame(frame);
    remote_render(&r, 1000);
    memcpy(saved, frame, sizeof frame);
    remote_render(&r, 3000);
    assert(!memcmp(saved, frame, sizeof frame));
    remote_render(&r, 5000);
    assert(memcmp(saved, frame, 240 * 480 * 2));
    assert(!memcmp(saved + 240 * 480, frame + 240 * 480, 240 * 480 * 2));
    r.state.track[0] = 'B';
    remote_render(&r, 6000);
    assert(!memcmp(saved, frame, sizeof frame));
    r.state.rgb = 0x00ffff;
    remote_render(&r, 6100);
    assert(!memcmp(saved, frame, sizeof frame));
    remote_render(&r, 6260);
    assert(memcmp(saved, frame, sizeof frame));
    r.mode = MODE_SPECTRUM;
    remote_render(&r, 6500);
    memcpy(saved, frame, sizeof frame);
    r.state.audio_available = true;
    remote_render(&r, 6500);
    assert(memcmp(saved, frame, sizeof frame));
    memcpy(saved, frame, sizeof frame);
    r.state.rgb = 0xff0000;
    remote_render(&r, 6500);
    assert(!memcmp(saved, frame, sizeof frame));
    r.mode = MODE_NOW_PLAYING;
    remote_render(&r, 7000);
    memcpy(saved, frame, sizeof frame);
    r.overlay = true;
    remote_render(&r, 7200);
    assert(memcmp(saved, frame, sizeof frame));
    views_stop();
}
int main(void)
{
    test_unicode();
    test_frames();
}
