#include "packet.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    // tests/fixtures/v1.json
    uint8_t raw[74] = { [0] = 1, [8] = 7, [16] = 1, [24] = 42,
                        [58] = 0xb6, 0x79, 0xb0, 0x24, 0xef, 0x3e, 0x1c, 0x33, 0x12, 0x7b, 0x3d, 0x94, 0xd7, 0x32, 0x7f, 0x90
                      };
    audio_session_t s = {.session = 7};
    uint8_t levels[33];
    for (int i = 0; i < 32; i++) {
        s.key[i] = i;
    }
    for (int i = 0; i < 33; i++) {
        raw[25 + i] = i;
    }
    assert(!packet_read(&s, raw, 73, levels));
    assert(!packet_read(&s, raw, 75, levels));
    raw[73] ^= 1;
    assert(!packet_read(&s, raw, 74, levels));
    raw[73] ^= 1;
    s.session = 8;
    assert(!packet_read(&s, raw, 74, levels));
    s.session = 7;
    assert(packet_read(&s, raw, 74, levels));
    assert(!memcmp(levels, raw + 25, 33));
    assert(!packet_read(&s, raw, 74, levels));
    s.last = 2;
    assert(!packet_read(&s, raw, 74, levels));
    cover_t cover = {.generation = 3, .track = "t"};
    assert(!cover_accept(&cover, 2, "t", 0, 10, 5));
    assert(cover_accept(&cover, 3, "t", 0, 10, 5));
    assert(!cover_accept(&cover, 3, "x", 5, 10, 5));
    assert(!cover_accept(&cover, 3, "t", 6, 10, 4));
    assert(cover_accept(&cover, 3, "t", 5, 10, 5));
}
