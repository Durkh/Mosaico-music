#include "views.h"
#include "atlas.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

enum { W = 480, AREA = W * W, DIAL_WIDTH = 242, HOLD = 2000, SPEED = 24, WHITE = 0xffffff };
typedef unsigned rgb;
typedef uint16_t pixel;
static struct {
    pixel *frame, *art, *paper;
    bool has_art, modal, keypad;
    char lines[3][128], track[REMOTE_TEXT_BYTES];
    uint64_t generation, start, transition, last;
    unsigned revision;
    int opacity;
    rgb light, from, target;
} v;

bool views_start(void)
{
    v.art = malloc(AREA * sizeof(pixel));
    v.paper = malloc(AREA * sizeof(pixel));
    return v.art && v.paper;
}
void views_stop(void)
{
    free(v.art);
    free(v.paper);
    memset(&v, 0, sizeof v);
}
void views_frame(pixel *pixels)
{
    v.frame = pixels;
}
void remote_art(const pixel *pixels)
{
    v.has_art = pixels != NULL;
    if (pixels) {
        memcpy(v.art, pixels, AREA * sizeof(pixel));
    }
}
bool views_modal(void)
{
    return v.modal;
}
unsigned views_revision(void)
{
    return v.revision;
}
void remote_setup(const char *a, const char *b, const char *c, bool keypad)
{
    const char *lines[] = {a, b, c};
    bool changed = v.modal != (a != NULL) || v.keypad != keypad;
    v.modal = a != NULL;
    v.keypad = keypad;
    for (int i = 0; i < 3; i++) {
        const char *s = lines[i] ? lines[i] : "";
        if (strcmp(s, v.lines[i])) {
            changed = true;
        }
        snprintf(v.lines[i], sizeof v.lines[i], "%s", s);
    }
    if (changed) {
        v.revision++;
    }
}

static pixel pack(rgb c)
{
    return ((c >> 8) & 0xf800) | ((c >> 5) & 2016) | ((c >> 3) & 31);
}
static rgb unpack(pixel p)
{
    return ((p & 0xf800) << 8) | ((p & 2016) << 5) | ((p & 31) << 3);
}
static rgb mix(rgb a, rgb b, unsigned f)
{
    unsigned mask = 0xff00ff;
    return ((((a & mask) * (256 - f) + (b & mask) * f) >> 8) & mask) |
           ((((a & 65280) * (256 - f) + (b & 65280) * f) >> 8) & 65280);
}
static void dot(int x, int y, rgb c, int alpha)
{
    if ((unsigned)x >= W || (unsigned)y >= W || !alpha) {
        return;
    }
    pixel *p = v.frame + y * W + x;
    *p = pack(alpha >= 256 ? c : mix(unpack(*p), c, alpha));
}
static void rect(int x, int y, int w, int h, rgb c)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) {
            dot(i, j, c, 256);
        }
}

// Packed atlas records are little endian, independent of host alignment.
static unsigned word(const unsigned char *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24;
}
static const unsigned char *glyph(unsigned cp, bool serif)
{
    unsigned key = cp + (serif ? 65536 : 0);
    unsigned lo = 0, hi = word(atlas);
    while (lo < hi) {
        unsigned m = (lo + hi) / 2;
        const unsigned char *p = atlas + 4 + 14 * m;
        if (word(p) == key) {
            return p;
        }
        if (word(p) < key) {
            lo = m + 1;
        } else {
            hi = m;
        }
    }
    return atlas + 4 + 14 * (word(atlas) - 1);
}

static unsigned decode(const char **s)
{
    unsigned c = (unsigned char) * (*s)++;
    if (c < 128) {
        return c;
    }
    if (c < 192 || c > 244) {
        return 0xfffd;
    }
    int n = c < 224 ? 1 : c < 240 ? 2 : 3;
    c &= 63 >> n;
    while (n--) {
        if ((**s & 192) != 128) {
            return 0xfffd;
        }
        c = (c << 6) | (*(*s)++ & 63);
    }
    return c;
}

// Apply Garamond's standard Latin ligatures before both measurement and drawing.
static unsigned cluster(const char **s, bool serif)
{
    unsigned cp = decode(s);
    if (!serif || cp != 'f') {
        return cp;
    }
    const char *p = *s;
    bool pair = *p == 'f';
    if (pair) {
        p++;
    }
    if (*p == 'i' || *p == 'l') {
        *s = p + 1;
        return (pair ? 0xfb03 : 0xfb01) + (*p == 'l');
    }
    *s = p;
    return pair ? 0xfb00 : cp;
}

static int run(const char *s, int x, int y, int size, rgb color, bool serif, int left, int right,
               bool fade)
{
    int pen = 0;
    while (*s) {
        const unsigned char *g = glyph(cluster(&s, serif), serif);
        int scale = g[13], w = g[10], h = g[11];
        int gx = x + (pen + 128) / 256 + (int8_t)g[8] * size / scale;
        int gy = y + (int8_t)g[9] * size / scale;
        pen += g[12] * size * 64 / scale;
        if (right <= left || gx + w * size / scale < left) {
            continue;
        }
        if (gx >= right) {
            break;
        }
        const unsigned char *mask = atlas + 4 + 14 * word(atlas) + word(g + 4);
        for (int j = 0; j * scale < h * size; j++)
            for (int i = 0; i * scale < w * size; i++) {
                int px = gx + i;
                if (px < left || px >= right) {
                    continue;
                }
                int k = (j * scale / size) * w + i * scale / size;
                int alpha = ((mask[k / 2] >> ((k & 1) ? 0 : 4)) & 15) * 17;
                if (fade && px - left < 12) {
                    alpha = alpha * (px - left) / 12;
                }
                if (fade && right - px < 12) {
                    alpha = alpha * (right - px) / 12;
                }
                dot(px, gy + j, color, alpha);
            }
    }
    return (pen + 128) / 256;
}
static int measure(const char *s, int size, bool serif)
{
    return run(s, 0, 0, size, 0, serif, 0, 0, false);
}
static layout_t layout(const char *s, int max, int min, int width, bool serif, uint64_t elapsed)
{
    layout_t l = {.width = width, .font_px = max};
    while ((l.length = measure(s, l.font_px, serif)) > width && l.font_px > min) {
        l.font_px--;
    }
    int d = l.length - width;
    if (d > 0) {
        l.scroll = true;
        int travel = (d * 1000 + SPEED - 1) / SPEED;
        int half = travel + HOLD;
        int t = elapsed % (half * 2);
        int movement = t % half - HOLD;
        if (movement < 0) {
            movement = 0;
        }
        l.offset = movement * SPEED / 1000;
        if (t >= half) {
            l.offset = d - l.offset;
        }
    }
    return l;
}
layout_t dial_layout(const char *s, uint64_t elapsed)
{
    return layout(s, 24, 20, DIAL_WIDTH, true, elapsed);
}
static void label(const char *s, int x, int y, int size, int width, rgb c, bool center)
{
    layout_t l = layout(s, size, 13, width, false, 0);
    if (center) {
        x -= l.length / 2;
    }
    run(s, x, y, l.font_px, c, false, x, x + width, false);
}
static void line(const char *s, int y, int size, rgb color, bool serif, uint64_t ms)
{
    layout_t l = serif ? dial_layout(s, ms) : layout(s, size, size * 3 / 4, 416, false, ms);
    int left = 240 - l.width / 2;
    int x = serif && !l.scroll ? 240 - l.length / 2 : left - l.offset;
    run(s, x, y, l.font_px, color, serif, left, left + l.width, l.scroll);
}

static void stamp(int x, int y, int radius, rgb c, int alpha)
{
    for (int j = -radius; j <= radius; j++)
        for (int i = -radius; i <= radius; i++)
            if (i * i + j * j <= radius * radius) {
                dot(x + i, y + j, c, alpha);
            }
}

static void timecode(int64_t ms, bool right)
{
    if (ms < 0) {
        return;
    }
    char text[32];
    snprintf(text, sizeof text, "%lld:%02d", (long long)(ms / 60000), (int)(ms / 1000 % 60));
    label(text, right ? 442 - measure(text, 19, false) : 38, 446, 19, 200, WHITE, false);
}

static void now_playing(remote_t *r, uint64_t elapsed)
{
    if (v.has_art) {
        memcpy(v.frame, v.art, AREA * 2);
    } else
        for (int y = 0; y < W; y++) {
            rect(0, y, W, 1, mix(0x483866, 0x181226, y / 2));
        }
    for (int y = 210; y < W; y++) {
        int alpha = y < 315 ? (y - 210) * 2 : 210 + (y - 315) / 4;
        for (int x = 0; x < W; x++) {
            dot(x, y, 0x090815, alpha);
        }
    }
    line(r->state.title, 337, 46, WHITE, false, elapsed);
    line(r->state.artist, 375, 25, 0xffd2c0, false, elapsed);
    if (r->show_progress) {
        rect(34, 404, 412, 6, 0x4a4659);
        rect(34, 404, (int)(412.0 * r->position_ms / r->state.duration_ms), 6, 0xffaf80);
    }
    timecode(r->position_ms, false);
    timecode(r->state.duration_ms, true);
}

static void spectrum(remote_t *r, uint64_t elapsed)
{
    static const rgb stops[] = {0x288aff, 0x534bff, 0x883aff, 0xbd49ff, 0xea99ff};
    rect(0, 0, W, W, 0x0a0c10);
    line(r->state.title, 58, 29, WHITE, false, elapsed);
    line(r->state.artist, 88, 19, 0xa9acbb, false, elapsed);
    for (int j = 0; j < 31; j++) {
        int x = 25 + j * 14;
        for (int k = 0; k < 30 * r->levels[j]; k++) {
            int stop = k * 4 / 30;
            rect(x, 389 - k * 9, 10, 6, mix(stops[stop], stops[stop + 1], (k * 4 % 30) * 256 / 30));
        }
        rect(x, 383 - 270 * r->peaks[j], 10, 3, 0xe4c3ff);
    }
    label("40 Hz", 35, 438, 17, 100, 0xa9acbb, false);
    label("1 kHz", 240, 438, 17, 100, 0xa9acbb, true);
    label("16 kHz", 387, 438, 17, 100, 0xa9acbb, false);
}

static void spoke(int y, float angle, int a, int b, int thickness, rgb c, int offset)
{
    float dx = sinf(angle), dy = -cosf(angle);
    for (int i = a; i < b; i++)
        stamp(240 + offset + lroundf(i * dx), y + offset + lroundf(i * dy), thickness, c,
              offset ? 24 : 256);
}

static bool inside(int x, int y, int radius)
{
    if (x < 0) {
        x = 0;
    }
    if (y < 0) {
        y = 0;
    }
    return x * x + y * y <= radius * radius;
}

static void paper(rgb light)
{
    static const char *marks[] = {"-20", "-10", "-7", "-5", "-3", "-1", "0", "+1", "+3"};
    pixel *out = v.frame;
    v.frame = v.paper;
    rect(0, 0, W, W, 0x0a0c10);
    for (int y = 15; y < 237; y++)
        for (int x = 14; x < 466; x++) {
            int dx = abs(x - 240), dy = abs(y - 126);
            if (!inside(dx - 205, dy - 90, 21)) {
                continue;
            }
            rgb c = y < 134 ? mix(0xc5b288, 0x292219, (y - 15) * 2)
                    : mix(0x292219, 0x887a60, (y - 134) * 2);
            if (inside(dx - 205, dy - 90, 18)) {
                c = 0x090710;
            }
            if (inside(dx - 203, dy - 88, 15)) {
                int radius = sqrtf(dx * dx + dy * dy);
                c = mix(0xffebc3, 0xb28c5c, radius * radius / 246);
                int dist = sqrtf((y - 14) * (y - 14) + dx * dx * .154f);
                if (dist < 135) {
                    c = mix(c, light, (135 - dist) * 256 / 135);
                }
                if (dx < 149 && y < 31) {
                    c = light;
                }
                if (y < 82 + x / 5) {
                    c = mix(c, WHITE, 12);
                }
            }
            dot(x, y, c, 256);
        }
    for (int j = 0; j <= 40; j++) {
        float a = (j - 20) * .047f;
        rgb ink = j >= 30 ? 0xaa2919 : 0x271d16;
        spoke(222, a, j % 5 ? 168 : 158, 178, 1, ink, 0);
        if (!(j % 5)) {
            label(marks[j / 5], 240 + 137 * sinf(a), 228 - 137 * cosf(a), 16, 40, ink, true);
        }
    }
    memcpy(v.paper + 246 * W, v.paper + 15 * W, 222 * W * 2);
    label("L", 47, 61, 21, 40, 0x443223, false);
    label("R", 47, 292, 21, 40, 0x443223, false);
    v.frame = out;
    v.light = light;
}

static void meters(remote_t *r, uint64_t elapsed, uint64_t ms)
{
    rgb target = r->state.rgb ? r->state.rgb : 0x941aff;
    if (target != v.target) {
        v.from = v.light ? v.light : target;
        v.target = target;
        v.transition = ms;
    }
    int t = ms - v.transition < 320 ? (ms - v.transition) * 256 / 320 : 256;
    rgb light = mix(v.from, target, t);
    if (light != v.light) {
        paper(light);
    }
    memcpy(v.frame, v.paper, AREA * 2);
    for (int k = 0; k < 2; k++) {
        int y = 222 + 231 * k;
        line(k ? r->state.album : r->state.title, y - 62, 24, 0x39291f, true, elapsed);
        float a = (r->levels[31 + k] - .5f) * 1.88f;
        spoke(y, a, 0, 183, 4, 0x100523, 5);
        spoke(y, a, 0, 183, 2, 0x862315, 0);
        for (int j = -23; j < 7; j++)
            for (int i = -31; i <= 31; i++) {
                if (inside(abs(i) - 9, -j, 23)) {
                    rgb c = inside(abs(i) - 7, -j, 19) ? 0x261e18
                            : mix(0xcaba90, 0x655843, (j + 23) * 8);
                    dot(240 + i, y + j, c, 256);
                }
            }
    }
}

static void controls(remote_t *r, int alpha)
{
    for (int i = 0; i < AREA; i++) {
        v.frame[i] = pack(mix(unpack(v.frame[i]), 0x050310, alpha / 2));
    }
    for (int i = 0; i < 3; i++) {
        int x = 120 + i * 120;
        stamp(x, 240, 48, WHITE, alpha / 3);
        stamp(x, 240, 46, 0x1b1527, alpha * 3 / 4);
        int ink = remote_enabled(r, (action_t)(1 << i)) ? alpha : alpha / 3;
        if (i == 1 && r->state.status == STATUS_PLAYING) {
            for (int j = -15; j < 15; j++)
                for (int k = 5; k < 13; k++) {
                    dot(x - k, 240 + j, WHITE, ink);
                    dot(x + k, 240 + j, WHITE, ink);
                }
        } else {
            int sign = i == 0 ? -1 : 1;
            for (int j = -15; j <= 15; j++)
                for (int k = -10; k < 15 - abs(j) * 5 / 3; k++) {
                    dot(x + sign * k, 240 + j, WHITE, ink);
                }
            if (i != 1)
                for (int j = -15; j <= 15; j++)
                    for (int k = 12; k < 17; k++) {
                        dot(x + sign * k, 240 + j, WHITE, ink);
                    }
        }
    }
}

static void settings(void)
{
    rect(0, 0, W, W, 0x11111c);
    if (!v.keypad) {
        label("MUSIC REMOTE", 240, 92, 17, 390, 0xbc92ff, true);
    }
    label(v.lines[0], 240, v.keypad ? 60 : 198, 29, 420, WHITE, true);
    label(v.lines[1], 240, v.keypad ? 105 : 246, 23, 420, 0xd0cbdd, true);
    if (v.keypad)
        for (int i = 0; i < 12; i++) {
            char ch[] = {"123456789.0<"[i], 0};
            int x = 140 + (i % 3) * 100, y = 174 + i / 3 * 60;
            rect(x - 47, y - 27, 94, 54, 0x262535);
            label(ch, x, y + 9, 26, 90, WHITE, true);
        }
    char actions[128];
    memcpy(actions, v.lines[2], sizeof actions);
    char *right = strstr(actions, "  ");
    if (right) {
        *right++ = 0;
        while (*right == ' ') {
            right++;
        }
    }
    rect(35, 394, 183, 62, 0x29283a);
    rect(262, 394, 183, 62, 0x693cc7);
    label(actions, 126, 432, 21, 165, WHITE, true);
    label(right ? right : "", 353, 432, 21, 165, WHITE, true);
}

void remote_render(remote_t *r, uint64_t ms)
{
    if (v.modal) {
        settings();
        return;
    }
    if (v.generation != r->state.generation || strcmp(r->state.track, v.track)) {
        v.generation = r->state.generation;
        memcpy(v.track, r->state.track, sizeof v.track);
        v.start = ms;
    }
    uint64_t elapsed = ms - v.start;
    switch (r->mode) {
    case MODE_SPECTRUM:
        spectrum(r, elapsed);
        break;
    case MODE_VU:
        meters(r, elapsed, ms);
        break;
    default:
        now_playing(r, elapsed);
        break;
    }
    if (!r->connected) {
        rect(135, 20, 210, 36, 0x191327);
        label("Reconnecting…", 240, 45, 18, 200, WHITE, true);
    } else if (!r->state.audio_available) {
        rect(134, 218, 212, 44, 0x191327);
        label("Audio unavailable", 240, 246, 18, 200, WHITE, true);
    }
    int step = ms - v.last > 160 ? 256 : (ms - v.last) * 256 / 160;
    v.last = ms;
    v.opacity += r->overlay ? step : -step;
    if (v.opacity < 0) {
        v.opacity = 0;
    }
    if (v.opacity > 256) {
        v.opacity = 256;
    }
    if (v.opacity) {
        controls(r, v.opacity);
    }
}
