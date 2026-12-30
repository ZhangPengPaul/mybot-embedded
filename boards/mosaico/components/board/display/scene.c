// SPDX-License-Identifier: Apache-2.0
// A single RGB565 layer for LVGL, also used by the offline simulator.
// All artwork and glyph masks are immutable. No frame-time heap allocation.
#include "companion.h"
#include "frame.h"
#include "qr/qrcodegen.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

enum { W = SCREEN_EDGE, H = SCREEN_EDGE, SW = 256, SH = 232 };
#define INK 0x291c16
#define IVORY 0xfff9f2
#define MIST 0xccc5c5
#define SOFT 0xaaa6b2
#define AMBER 0xffbf70
#define GOLD 0xffcf8a
#define STONE 0x34323c
#define SURFACE 0x272631
#define RUST 0xff796b
#define JADE 0x8ce4c1

typedef struct {
    uint16_t cp;
    int8_t left, top;
    uint8_t width, height, advance, reserved;
    uint32_t offset;
} glyph_t;
_Static_assert(sizeof(glyph_t) == 12, "glyph index size");
static const uint8_t *assets;
static const uint16_t *sky, *body;
static const uint8_t *opacity;
static uint16_t *screen;
static const pet_ui_t *ui;
static uint32_t ticks;
static float phase;

static const char *label(ui_text_id_t id) {
    return ui_text(ui->language, id);
}

void pet_load_art(const uint8_t *art) {
    assets = art;
    sky = (const uint16_t *)(art + 64);
    body = sky + W * H;
    opacity = (const uint8_t *)(body + SW * SH);
}
static inline int lo(int a, int b) {
    return a < b ? a : b;
}
static inline int hi(int a, int b) {
    return a > b ? a : b;
}
static inline int clamp(int x, int a, int b) {
    return lo(hi(x, a), b);
}
static inline uint16_t hex(uint32_t v) {
    return ((v >> 8) & 0xf800) | ((v >> 5) & 0x7e0) | ((v >> 3) & 31);
}
static inline uint16_t blend(uint16_t bg, uint16_t fg, int a) {
    if (a >= 252)
        return fg;
    if (a < 4)
        return bg;
    uint32_t f = ((uint32_t)fg | (uint32_t)fg << 16) & 0x07e0f81f;
    uint32_t b = ((uint32_t)bg | (uint32_t)bg << 16) & 0x07e0f81f;
    uint32_t v = (b + ((f - b) * ((a + 4) >> 3) >> 5)) & 0x07e0f81f;
    return v | (v >> 16);
}
static void run(int x, int y, int n, uint16_t c, int a) {
    if ((unsigned)y >= H || x >= W || n <= 0 || x + n <= 0)
        return;
    int end = lo(W, x + n);
    x = hi(x, 0);
    uint16_t *p = screen + y * W + x;
    if (a >= 252)
        while (x++ < end)
            *p++ = c;
    else
        while (x++ < end) {
            *p = blend(*p, c, a);
            p++;
        }
}
static void box(int x, int y, int w, int h, int r, uint32_t col, int alpha) {
    uint16_t c = hex(col);
    if (w <= 0 || h <= 0 || alpha <= 0)
        return;
    r = lo(r, lo(w, h) / 2);
    for (int j = 0; j < h; j++) {
        float dy = (float)r - lo(j, h - 1 - j) - .5f;
        float cut = dy > 0 ? r - sqrtf((float)r * r - dy * dy) : 0;
        int px = (int)cut, extra = (int)((px + 1 - cut) * alpha);
        if (cut > px) {
            run(x + px, y + j, 1, c, extra);
            run(x + w - px - 1, y + j, 1, c, extra);
            px++;
        }
        run(x + px, y + j, w - 2 * px, c, alpha);
    }
}
static void oval(int x, int y, int rx, int ry, uint32_t c, int a) {
    if (rx <= 0 || ry <= 0)
        return;
    uint16_t color = hex(c);
    for (int j = -ry; j < ry; j++) {
        float dy = (j + .5f) / ry;
        float rw = rx * sqrtf(1 - dy * dy);
        int ww = (int)rw;
        run(x - ww, y + j, 2 * ww, color, a);
        run(x - ww - 1, y + j, 1, color, (int)(a * (rw - ww)));
        run(x + ww, y + j, 1, color, (int)(a * (rw - ww)));
    }
}
static void dot(int x, int y, int r, uint32_t c) {
    oval(x, y, r, r, c, 255);
}
static void stroke(float ax, float ay, float bx, float by, float thick, uint32_t c) {
    float dx = bx - ax, dy = by - ay;
    float inv = 1.f / (dx * dx + dy * dy + .00001f);
    int x0 = hi(0, lo((int)ax, (int)bx) - (int)thick - 1),
        x1 = lo(W - 1, hi((int)ax, (int)bx) + (int)thick + 1);
    int y0 = hi(0, lo((int)ay, (int)by) - (int)thick - 1),
        y1 = lo(H - 1, hi((int)ay, (int)by) + (int)thick + 1);
    uint16_t f = hex(c);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float u = x + .5f - ax, v = y + .5f - ay, q = (u * dx + v * dy) * inv;
            q = q < 0 ? 0 : q > 1 ? 1 : q;
            u -= q * dx;
            v -= q * dy;
            float a = thick * .5f + .52f - sqrtf(u * u + v * v);
            if (a > 0) {
                uint16_t *p = screen + y * W + x;
                *p = blend(*p, f, (int)(255 * a));
            }
        }
}
static void arc(int x, int y, int r, float start, float span, float thick, uint32_t color) {
    float sx = r * cosf(start), sy = r * sinf(start);
    int count = hi(5, (int)(r * fabsf(span) / 3.6f));
    float a = cosf(span / count), b = sinf(span / count);
    for (int j = 0; j < count; j++) {
        float tx = sx * a - sy * b, ty = sy * a + sx * b;
        stroke(x + sx, y + sy, x + tx, y + ty, thick, color);
        sx = tx;
        sy = ty;
    }
}
static void sparkle(int x, int y, int r, int a) {
    for (int i = -r; i <= r; i++) {
        int u = r - (i < 0 ? -i : i), w = (u * u * u) / (r * r * 2);
        run(x - w, y + i, 2 * w + 1, hex(0xffe4b2), a);
    }
}
static uint32_t nextch(const char **p) {
    const uint8_t *s = (const uint8_t *)*p;
    uint32_t c = *s++;
    if (c >= 128) {
        int n = c < 192 ? 0 : c < 224 ? 1 : c < 240 ? 2 : 3;
        c &= 0x7f >> (n + 1);
        while (n-- > 0) {
            if ((*s & 192) != 128) {
                c = '?';
                break;
            }
            c = (c << 6) | (*s++ & 63);
        }
    }
    *p = (const char *)s;
    return c;
}
static const glyph_t *glyph(int size, uint32_t cp) {
    const uint32_t *h = (const uint32_t *)assets + 2 * size;
    const glyph_t *f = (const glyph_t *)(assets + h[0]);
    int l = 0, r = h[1];
    while (l < r) {
        int m = (l + r) / 2;
        if (f[m].cp < cp)
            l = m + 1;
        else
            r = m;
    }
    if (l < (int)h[1] && f[l].cp == cp)
        return f + l;
    return f + (size == 3 ? 0 : '?' - 32);
}
static int width(const char *p, int size) {
    int n = 0;
    while (*p)
        n += glyph(size, nextch(&p))->advance;
    return n;
}
static void text(int x, int y, const char *p, int size, uint32_t c) {
    uint16_t color = hex(c);
    while (*p) {
        const glyph_t *g = glyph(size, nextch(&p));
        const uint8_t *mask = assets + g->offset;
        for (int j = 0; j < g->height; j++) {
            int dy = y + g->top + j;
            if ((unsigned)dy >= H)
                continue;
            for (int k = 0; k < g->width; k++) {
                int dx = x + g->left + k;
                unsigned a = mask[j * g->width + k];
                if (a && (unsigned)dx < W) {
                    uint16_t *dest = &screen[dy * W + dx];
                    *dest = blend(*dest, color, a);
                }
            }
        }
        x += g->advance;
    }
}
static void middle(int x, int y, const char *p, int size, uint32_t c) {
    text(x - width(p, size) / 2, y, p, size, c);
}
static void msg(int y, const char *p) {
    char first[128] = {0};
    size_t n = strcspn(p, "\n");
    if (!p[n]) {
        middle(240, y, p, width(p, 1) > 424 ? 0 : 1, MIST);
        return;
    }
    memcpy(first, p, lo(n, 127));
    middle(240, y - 14, first, 0, MIST);
    middle(240, y + 15, p + n + 1, 0, MIST);
}
static void elapsed(int x, int y, unsigned seconds, uint32_t c) {
    char buf[20];
    snprintf(buf, sizeof buf, "%02u:%02u", seconds / 60, seconds % 60);
    middle(x, y, buf, 1, c);
}

enum { NONE, MIC, LENS, TUNE, AUDIO, END, BACK, SUN, NET, RIGHT, QUIET, CHECK, GLOBE };
static void icon(int type, int x, int y, uint32_t c) {
    switch (type) {
    case QUIET:
    case MIC:
        if (type == QUIET) {
            stroke(x - 13, y - 13, x + 13, y + 13, 3, c);
            stroke(x + 5, y - 8, x + 5, y - 2, 3, c);
            arc(x, y - 8, 5, -2.32f, 2.32f, 3, c);
            stroke(x - 5, y, x - 5, y + 1, 3, c);
            arc(x, y, 5, 1.15f, 2, 3, c);
        } else {
            box(x - 5, y - 13, 10, 18, 5, c, 255);
        }
        arc(x, y, 10, type == QUIET ? 1.13f : 0, type == QUIET ? 2.01f : 3.142f, 2.6f, c);
        stroke(x, y + 10, x, y + 14, 2.7f, c);
        break;
    case LENS:
        box(x - 15, y - 10, 20, 21, 5, c, 255);
        for (int i = 0; i < 9; i++)
            box(x + 7 + i, y - 4 - i / 2, 1, 9 + i / 2 * 2, 0, c, 255);
        break;
    case TUNE:
        for (int j = -1; j <= 1; j += 2) {
            stroke(x - 13, y + j * 6, x + 13, y + j * 6, 2.5f, c);
            dot(x - j * 6, y + j * 6, 5, c);
            dot(x - j * 6, y + j * 6, 2, STONE);
        }
        break;
    case AUDIO:
        box(x - 14, y - 5, 8, 10, 2, c, 255);
        for (int j = 0; j < 8; j++)
            box(x - 9 + j, y - 5 - j, 1, 10 + 2 * j, 0, c, 255);
        arc(x - 3, y, 10, -.72f, 1.44f, 2.8f, c);
        arc(x - 3, y, 16, -.70f, 1.4f, 2.5f, c);
        break;
    case END:
        arc(x, y + 16, 23, -2.39f, 1.64f, 6, c);
        stroke(x - 18, y + 5, x - 12, y + 1, 8, c);
        stroke(x + 18, y + 5, x + 12, y + 1, 8, c);
        break;
    case BACK:
    case RIGHT: {
        int sign = type == BACK ? -1 : 1;
        stroke(x - sign * 4, y - 10, x + sign * 6, y, 3, c);
        stroke(x + sign * 6, y, x - sign * 4, y + 10, 3, c);
        break;
    }
    case SUN:
        dot(x, y, 7, c);
        for (int k = 0; k < 8; k++) {
            float dx = cosf(k * .7854f), dy = sinf(k * .7854f);
            stroke(x + 10 * dx, y + 10 * dy, x + 14 * dx, y + 14 * dy, 2, c);
        }
        break;
    case NET:
        dot(x, y + 8, 3, c);
        arc(x, y + 11, 10, -2.32f, 1.5f, 3, c);
        arc(x, y + 11, 17, -2.32f, 1.5f, 3, c);
        arc(x, y + 11, 24, -2.32f, 1.5f, 3, c);
        break;
    case GLOBE:
        arc(x, y, 13, 0, 6.284f, 2.3f, c);
        stroke(x - 12, y, x + 12, y, 2.1f, c);
        for (int i = -1; i <= 1; i += 2)
            for (int j = -6; j < 6; j++) {
                float a = j * .2618f, b = (j + 1) * .2618f;
                stroke(x + i * 6 * cosf(a), y + 13 * sinf(a), x + i * 6 * cosf(b), y + 13 * sinf(b),
                       1.9f, c);
            }
        break;
    case CHECK:
        stroke(x - 8, y, x - 2, y + 6, 3, c);
        stroke(x - 2, y + 6, x + 10, y - 7, 3, c);
        break;
    }
}
static void surface(int x, int y, int w, int h, bool on, uint32_t c) {
    int p = on ? 3 : 0, r = h / 2;
    if (c == STONE) {
        box(x - w / 2 + p, y - h / 2 + p, w - 2 * p, h - 2 * p, r, 0x554f54, 255);
        box(x - w / 2 + 1 + p, y - h / 2 + 1 + p, w - 2 - 2 * p, h - 2 - 2 * p, r - 1,
            on ? 0x4d4444 : 0x302e37, 255);
    } else {
        box(x - w / 2 + p, y - h / 2 + p, w - 2 * p, h - 2 * p, r, c, 255);
        if (on)
            box(x - w / 2 + p, y - h / 2 + p, w - 2 * p, h - 2 * p, r, 0x22110c, 56);
    }
}
static void button(int x, int y, int w, int h, hit_t hit, uint32_t c, int kind, const char *label) {
    uint32_t fg = (c == STONE || c == RUST) ? IVORY : INK;
    surface(x, y, w, h, ui->hit == hit, c);
    int size = label && width(label, 1) > w - 29 - (kind ? 34 : 0) ? 0 : 1;
    int span = label ? width(label, size) : 0;
    if (kind)
        icon(kind, x - (span ? span / 2 + 7 : 0), y, fg);
    if (label)
        middle(x + (kind ? 20 : 0), y - 1, label, size, fg);
}
// On the call screen, voice energy comes from PCM samples. Gaze is driven
// only by the finger position and the idle animation, never by face tracking.
static void companion(int x, int y, int scale, int face) {
    bool sleepy = ui->asleep;
    bool delight = ui->pet_at && ticks - ui->pet_at < 1250;
    bool looking =
        (ui->touch_at && ticks - ui->touch_at < 2100) || ui->hit == HIT_LOOK || ui->hit == HIT_PET;
    bool seeing = pet_video(ui);
    int amp = pet_live(ui) ? ui->output : 0;
    float size = scale * .01f;
    float b = sinf(phase * (sleepy ? 1.3f : 1.97f));
    int beat = delight ? (int)(9 * sinf((ticks - ui->pet_at) * .01005f)) : 0;
    y += (int)((b * 4 - beat) * size);
    if (ui->hit == HIT_PET)
        y += 6;
    int w = (int)(SW * size), h = (int)((SH + b * 4 + (ui->hit == HIT_PET ? -12 : 0)) * size);
    int x0 = x - w / 2, y0 = y - h / 2;
    int step = SW * 65536 / w;
    for (int j = 0; j < h; j++) {
        int dstY = j + y0;
        if ((unsigned)dstY >= H)
            continue;
        unsigned srcY = (unsigned)(j * SH / h) * SW;
        int end = lo(w, W - x0);
        for (int i = hi(-x0, 0); i < end; i++) {
            unsigned at = srcY + ((i * step) >> 16);
            uint16_t *p = screen + dstY * W + x0 + i;
            if (opacity[at])
                *p = blend(*p, body[at], opacity[at]);
        }
    }
    int dx = seeing ? -9 : (int)(3 * sinf(.89f * phase)), dy = seeing ? 4 : 0;
    if (ui->pondering) {
        dx = seeing ? -12 : 11;
        dy = -10;
    } else if (ui->activity == AGENT_LISTENING) {
        dy = 6;
        dx = seeing ? -13 : 0;
    }
    if (looking) {
        dx = clamp((ui->look_x - x) / 9, -15, 15);
        dy = clamp((ui->look_y - y) / 10, -8, 10);
    }
    int cx = x + (int)(dx * size), cy = y + (int)((12 + dy) * size);
    uint32_t blink = ticks % 4730;
    if (ticks % 11210 < 130)
        blink = ticks % 11210;
    int height = blink < 185 ? hi(3, (int)(39 * fabsf(1 - blink / 92.f))) : 39;
    if (ui->activity == AGENT_LISTENING)
        height += 4;
    int eye = hi(8, (int)(22 * size)), eh = hi(3, (int)(height * size));
    for (int side = -1; side <= 1; side += 2) {
        int ex = cx + (int)(side * 44 * size);
        if (sleepy || delight || face == 1 || face == 2) {
            float dir = delight || face == 1 ? 1 : -1;
            float r = 14 * size;
            for (int i = -4; i < 4; i++) {
                float t = i / 4.f, k = (i + 1) / 4.f;
                stroke(ex + t * r, cy + dir * (8 * t * t - 3) * size, ex + k * r,
                       cy + dir * (8 * k * k - 3) * size, hi(3, 6 * size), INK);
            }
        } else {
            box(ex - eye / 2, cy - eh / 2, eye, eh, eye / 2, 0x3c1c13, 255);
            if (eh > 10) {
                box(ex - eye / 2 + 1, cy - eh / 2 + 1, eye - 2, eh - 3, eye / 2, 0x281b1b, 255);
                dot(ex - (int)(4 * size), cy - eh / 5, hi(2, 4 * size), 0xfff3cb);
                if (size > .72f)
                    dot(ex + 3, cy - eh / 5 + 7, 2, 0x8a6454);
            }
        }
        // Warm reflected light just below the cheeks.
        if (!sleepy) {
            oval(ex + (int)(side * 23 * size), cy + (int)(20 * size), hi(4, 14 * size), hi(2, 5 * size),
                 0xff8062, delight ? 160 : 75);
        }
    }
    int mouth = cy + (int)(17 * size);
    if (ui->pondering && !delight && !sleepy) {
        oval(cx, mouth, hi(3, 6 * size), hi(2, 5 * size), INK, 255);
    } else if (amp > 4 || delight) {
        int ry = hi(3, (delight ? 10 : 5 + amp * 12 / 100) * size);
        oval(cx, mouth, hi(4, 12 * size), ry, 0x57231e, 255);
        oval(cx, mouth + ry / 2, hi(3, 8 * size), hi(2, ry / 3), 0xff8c75, 230);
    } else if (sleepy) {
        oval(cx, mouth, hi(2, 4 * size), hi(2, 5 * size), INK, 255);
    } else {
        float r = 12 * size;
        for (int i = -4; i < 4; i++) {
            float a = i / 4.f, k = (i + 1) / 4.f, m = face == 2 ? -1 : 1;
            stroke(cx + a * r, mouth + (3 - 7 * a * a) * size * m, cx + k * r,
                   mouth + (3 - 7 * k * k) * size * m, hi(2, 4 * size), INK);
        }
    }
    if (!sleepy) {
        sparkle(x - (int)(132 * size), y - (int)(23 * size),
                hi(4, (int)((delight ? 18 : 10) * size + 2 * sinf(phase * 2))), 204);
        sparkle(x + (int)(109 * size), y - (int)(74 * size), hi(3, 9 * size),
                169 + (int)(59 * sinf(phase * 2.2f)));
        if (delight || looking) {
            sparkle(x + (int)(138 * size), y + (int)(38 * size), hi(3, 12 * size), 192);
            sparkle(x - (int)(102 * size), y - (int)(77 * size), hi(3, 7 * size), 215);
        }
    }
}
static void top(void) {
    if (ui->hour >= 0)
        elapsed(73, 44, ui->hour * 60 + ui->minute, IVORY);
    else
        text(27, 44, "MyBot", 1, IVORY);
    icon(NET, 134, 46, MIST);
    button(426, 46, 64, 64, HIT_SETTINGS, STONE, TUNE, NULL);
}
static void level(int x, int y) {
    if (ui->pondering && !ui->muted) {
        for (int i = -1; i <= 1; i++)
            dot(x + 14 * i, y - (int)(3 * sinf(phase * 5 - i * 1.45f)), 4, GOLD);
        return;
    }
    int amp = hi(ui->muted ? 0 : ui->input, ui->output);
    for (int i = -3; i <= 3; i++) {
        int h = 5 + (int)((.52f + .44f * sinf(phase * 14 + i * 1.8f)) * (amp * 24 / 100));
        if (i == 0)
            h += amp / 12;
        box(x + 10 * i - 3, y - h / 2, 6, h, 3, ui->talking ? GOLD : ui->muted ? SOFT : JADE, 255);
    }
}
static void slider(int left, int right, int y, int amount, int min) {
    int x = clamp(left + (right - left) * amount / 100, left, right);
    box(left, y - 6, right - left, 12, 6, 0x524d53, 255);
    box(left, y - 6, x - left, 12, 6, AMBER, 255);
    if (min)
        dot(left + (right - left) * min / 100, y, 3, GOLD);
    dot(x, y, 16, IVORY);
}
static void settings(void) {
    button(53, 50, 60, 60, HIT_BACK, STONE, BACK, NULL);
    middle(240, 48, label(TXT_SETTINGS), 2, IVORY);
    for (int i = 0; i < 2; i++) {
        int y = i ? BRIGHTNESS_Y : VOLUME_Y;
        int amount = i ? ui->light : ui->volume;
        char buf[12];
        snprintf(buf, sizeof buf, "%d%%", amount);
        icon(i ? SUN : AUDIO, 59, y - 37, AMBER);
        text(93, y - 38, label(i ? TXT_BRIGHTNESS : TXT_VOLUME), 1, IVORY);
        text(426 - width(buf, 1), y - 38, buf, 1, GOLD);
        slider(54, 426, y, amount, i ? 10 : 0);
    }
    icon(GLOBE, 59, 273, AMBER);
    text(93, 272, label(TXT_LANGUAGE), 1, IVORY);
    box(LANGUAGE_X, LANGUAGE_Y, LANGUAGE_W, LANGUAGE_H, LANGUAGE_H / 2, SURFACE, 255);
    for (int i = 0; i < 2; i++) {
        bool selected = ui->language == (i ? UI_CHINESE : UI_ENGLISH);
        bool pressed = ui->hit == (i ? HIT_CHINESE : HIT_ENGLISH);
        int x = LANGUAGE_X + i * LANGUAGE_W / 2;
        if (selected || pressed)
            box(x + 4, LANGUAGE_Y + 4, LANGUAGE_W / 2 - 8, LANGUAGE_H - 8, LANGUAGE_H / 2 - 4,
                selected ? AMBER : STONE, 255);
        middle(x + LANGUAGE_W / 4, LANGUAGE_Y + LANGUAGE_H / 2 - 1,
               label(i ? TXT_CHINESE : TXT_ENGLISH), 1, selected ? INK : IVORY);
    }
    box(36, NETWORK_Y - 32, 408, 64, 24, ui->hit == HIT_NETWORK ? STONE : SURFACE, 255);
    icon(NET, 66, NETWORK_Y, AMBER);
    text(98, NETWORK_Y - 1, label(TXT_WIFI_CHANGE), 1, IVORY);
    icon(RIGHT, 409, NETWORK_Y, MIST);
}
static void confirm(bool camera) {
    companion(240, 89, 59, 0);
    middle(240, 203, camera ? label(TXT_CAMERA_CONFIRM) : label(TXT_WIFI_CONFIRM), 2, IVORY);
    middle(240, 260, camera ? label(TXT_CAMERA_SHARING) : label(TXT_WIFI_INSTRUCTIONS), 1, MIST);
    middle(240, 297, camera ? label(TXT_CAMERA_END) : label(TXT_WIFI_SAVED), 1, MIST);
    button(107, 396, 160, 86, HIT_BACK, STONE, NONE, label(TXT_BACK));
    button(331, 396, 246, 86, HIT_OK, AMBER, camera ? LENS : NET,
           camera ? label(TXT_ALLOW_CAMERA) : label(TXT_WIFI_CONTINUE));
}
static const char *greeting(void) {
    if (ui->pet_at && ticks - ui->pet_at < 1400)
        return label(TXT_HERE);
    if (ui->hour < 0)
        return label(TXT_HELLO);
    if (ui->hour < 5)
        return label(TXT_NIGHT);
    if (ui->hour < 11)
        return label(TXT_MORNING);
    if (ui->hour < 14)
        return label(TXT_NOON);
    if (ui->hour < 18)
        return label(TXT_AFTERNOON);
    return label(TXT_EVENING);
}
static void home(void) {
    if (ui->asleep) {
        companion(240, 209, 77, 0);
        if (ui->hour >= 0)
            elapsed(240, 344, ui->hour * 60 + ui->minute, MIST);
        return;
    }
    top();
    companion(240, 165, 102, 0);
    middle(240, 309, greeting(), 2, IVORY);
    button(127, 395, 209, 88, HIT_VOICE, AMBER, MIC, label(TXT_CHAT));
    button(353, 395, 209, 88, HIT_VIDEO, STONE, LENS, label(TXT_LOOK));
}
static void dots(int y) {
    for (int i = -1; i <= 1; i++) {
        float s = sinf(phase * 5 - i * 1.4f);
        dot(240 + i * 20, y - (int)(3 * s), 5, i ? AMBER : IVORY);
    }
}
static void setup(void) {
    bool pairing = ui->page == UI_PAIR;
    text(44, 49, pairing ? label(TXT_PAIR) : label(TXT_WIFI_SETUP), 2, IVORY);
    bool cn = ui->language == UI_CHINESE;
    button(SETUP_LANGUAGE_X, SETUP_LANGUAGE_Y, 126, 55, cn ? HIT_ENGLISH : HIT_CHINESE, STONE, NONE,
           label(cn ? TXT_ENGLISH : TXT_SWITCH_ZH));
    if (pairing) {
        companion(240, 152, 61, 0);
        for (int i = 0; i < 6 && ui->detail[i]; i++) {
            char d[] = {ui->detail[i], 0};
            int x = 66 + 66 * i + (i >= 3 ? 18 : 0);
            box(x - 29, 247, 58, 86, 16, 0x3f3636, 255);
            middle(x, 287, d, 3, GOLD);
        }
        middle(240, 385, label(TXT_PAIR_ACTION), 1, IVORY);
        middle(240, 424, label(TXT_PAIR_CODE), 0, MIST);
    } else {
        const char *ss = ui->detail, *url = strchr(ss, '\n');
        char name[40];
        snprintf(name, sizeof name, "%.*s", (int)strcspn(ss, "\n"), ss);
        if (ui->qr[0]) {
            int side = qrcodegen_getSize(ui->qr);
            int unit = lo(6, 212 / (side + 8)), origin = 240 - (unit * side) / 2;
            box(132, 88, 216, 216, 17, 0xffffff, 255);
            for (int j = 0; j < side; j++)
                for (int i = 0; i < side; i++)
                    if (qrcodegen_getModule(ui->qr, i, j))
                        box(origin + i * unit, 196 - side * unit / 2 + j * unit, unit, unit, 0,
                            0x15151c, 255);
        } else
            companion(240, 181, 68, 0);
        middle(240, 326, ui->qr[0] ? label(TXT_WIFI_SCAN) : label(TXT_WIFI_JOIN), 0, IVORY);
        middle(240, 359, name, 1, GOLD);
        if (url)
            middle(240, 392, url + 1, 0, MIST);
        if (ui->page == UI_WIFI)
            middle(240, 441, label(TXT_WIFI_EXIT), 0, ui->hit == HIT_WIFI ? AMBER : IVORY);
    }
}
static void picture(const uint16_t *preview, int x, int y, int w, int h) {
    const int r = 24;
    box(x - 2, y - 2, w + 4, h + 4, r + 2, 0x645956, 255);
    if (preview && ui->has_frame) {
        for (int j = 0; j < h; j++) {
            int dy = hi(0, r - lo(j, h - 1 - j));
            int inset = dy ? r - (int)sqrtf((float)(r * r - dy * dy)) : 0;
            memcpy(screen + (y + j) * W + x + inset, preview + j * w + inset,
                   (w - 2 * inset) * sizeof(uint16_t));
        }
        uint32_t age = ticks - ui->touch_at;
        if (ui->touch_at && age < 1200) {
            int cx = clamp(ui->look_x, x + 32, x + w - 32), cy = clamp(ui->look_y, y + 32, y + h - 32);
            int rad = 21 + (int)(9 * sinf(age * .005f));
            for (int i = 0; i < 4; i++)
                arc(cx, cy, rad, i * 1.571f + .18f, 1.15f, 3, IVORY);
            sparkle(cx, cy, 7, 222);
        }
    } else {
        box(x, y, w, h, r, SURFACE, 255);
        icon(LENS, x + w / 2, y + h / 2 - 28, GOLD);
        middle(x + w / 2, y + h / 2 + 22,
               ui->page == UI_VIDEO_START ? label(TXT_OPENING) : label(TXT_WAITING), 0, IVORY);
    }
}
static void call_widgets(bool tall) {
    bool connected = pet_live(ui);
    if (connected) {
        button(tall ? 362 : 101, tall ? 291 : 397, tall ? 64 : 78, tall ? 64 : 78, HIT_MUTE,
               ui->muted ? AMBER : STONE, ui->muted ? QUIET : MIC, NULL);
        button(tall ? 440 : 379, tall ? 291 : 397, tall ? 64 : 78, tall ? 64 : 78, HIT_SOUND,
               ui->overlay == SHEET_VOLUME ? AMBER : STONE, AUDIO, NULL);
    }
    button(tall ? 399 : 240, 397, tall ? 110 : 123, 90, HIT_STOP, RUST, END, NULL);
    if (ui->overlay == SHEET_VOLUME) {
        box(21, 226, tall ? 297 : 438, 104, 24, 0x1d1c25, 248);
        char buf[20];
        snprintf(buf, sizeof buf, "%s  %d%%", label(TXT_VOLUME), ui->volume);
        text(46, 250, buf, 0, IVORY);
        slider(54, tall ? 282 : 425, 294, ui->volume, 0);
    }
}
static void live_view(const uint16_t *preview) {
    bool tall = !ui->landscape, connected = pet_live(ui);
    int x = tall ? 19 : 40, y = tall ? 58 : 41;
    picture(preview, x, y, tall ? 300 : 400, tall ? 400 : 300);
    bool watching = ui->page == UI_OBSERVING && ui->has_frame;
    const char *status = ui->page == UI_VIDEO_START ? label(TXT_CONNECTING)
                         : !ui->has_frame           ? label(TXT_NO_FRAME)
                         : ui->page == UI_DEGRADED  ? label(TXT_PAUSED)
                         : watching                 ? label(TXT_WATCHING)
                                                    : label(TXT_CAMERA_ON);
    uint32_t light = watching ? JADE : AMBER;
    int line = tall ? 29 : 20;
    dot(35, line, 6, light);
    text(55, line - 1, status, 0, light);
    if (connected)
        elapsed(tall ? 270 : 397, line - 1, (ticks - ui->started) / 1000, IVORY);
    // The companion glides to the edge of the viewfinder, looking at the
    // picture. Looking and speaking remain independent of preview cadence.
    int p = clamp((int)(ticks - ui->video_at), 0, 350);
    int remain = (350 - p) * (350 - p) / 350;
    int px = tall ? 396 : 414, py = tall ? 125 : 95;
    companion(px + (240 - px) * remain / 350, py + (165 - py) * remain / 350,
              (tall ? 67 : 44) + 28 * remain / 350, 0);
    if (tall) {
        int pulse = watching ? (int)(sinf(phase * 2) * 3) : 0;
        // Soft grip on the outer lip of the picture.
        oval(321, 160 + pulse, 9, 15, 0xfcac53, 252);
        oval(322, 155 + pulse, 7, 9, 0xffd891, 255);
        if (connected) {
            level(399, 211);
            middle(399, 236, pet_caption(ui), 0, ui->muted ? AMBER : IVORY);
        } else
            middle(399, 229, label(TXT_JOINING), 0, MIST);
    } else {
        if (connected)
            middle(236, 20, pet_caption(ui), 0, MIST);
    }
    call_widgets(tall);
}
static void voice(void) {
    bool connected = pet_live(ui);
    icon(MIC, 46, 46, ui->muted ? AMBER : JADE);
    if (connected)
        elapsed(105, 45, (ticks - ui->started) / 1000, IVORY);
    else
        text(70, 44, label(TXT_VOICE), 1, MIST);
    text(329, 45, label(TXT_CAMERA_OFF), 0, MIST);
    companion(240, 153, 96, 0);
    if (connected) {
        level(240, 278);
        middle(240, 316, ui->muted ? label(TXT_MIC_MUTED) : pet_caption(ui), 1,
               ui->muted ? GOLD : IVORY);
    } else {
        dots(278);
        middle(240, 316, label(TXT_CONNECTING), 1, IVORY);
    }
    call_widgets(false);
}
static void feedback(void) {
    bool error = ui->page == UI_NOTICE || ui->page == UI_ERROR;
    bool bye = ui->page == UI_BYE;
    companion(240, 139, 83, error ? 2 : bye ? 1 : 0);
    if (!error && !bye)
        dots(256);
    if (bye) {
        middle(240, 282, label(TXT_BYE), 2, IVORY);
        elapsed(240, 342, ui->duration, AMBER);
        middle(240, 413, label(TXT_TAP_BACK), 0, MIST);
    } else if (error) {
        middle(240, 268, ui->page == UI_ERROR ? label(TXT_ERROR_TITLE) : label(TXT_CALL_PAUSED), 2,
               IVORY);
        msg(315, ui->detail);
        if (ui->page == UI_NOTICE)
            button(240, 404, 245, 74, HIT_DISMISS, AMBER, NONE, label(TXT_GO_HOME));
    } else if (ui->page == UI_BOOT) {
        middle(240, 316, "MyBot", 2, IVORY);
    } else {
        msg(310, ui->detail);
        if (ui->page == UI_WAIT)
            button(240, 402, 245, 74, HIT_WIFI, STONE, NET, label(TXT_WIFI_CHANGE));
    }
}
void pet_render(const pet_ui_t *s, uint32_t now, const uint16_t *preview, uint16_t *pixels) {
    ui = s;
    ticks = now;
    screen = pixels;
    phase = (now % 3600000) * .001f;
    memcpy(screen, sky, W * H * 2);
    if (s->overlay == SHEET_SETTINGS)
        settings();
    else if (s->overlay == SHEET_CONSENT || s->overlay == SHEET_NETWORK)
        confirm(s->overlay == SHEET_CONSENT);
    else if (s->page == UI_READY)
        home();
    else if (s->page == UI_PAIR || s->page == UI_WIFI || s->page == UI_FIRST_WIFI)
        setup();
    else if (pet_video(s))
        live_view(preview);
    else if (pet_busy(s))
        voice();
    else
        feedback();
}
