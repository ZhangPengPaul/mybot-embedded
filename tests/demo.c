// SPDX-License-Identifier: Apache-2.0
// Host-only harness. All UI drawing, hit testing and animation live in board firmware.
#include "companion.h"
#include "frame.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

#ifdef __wasm__
#define EXPORT(n) __attribute__((export_name(#n)))
#else
#define EXPORT(n)
#endif
static pet_ui_t state;
static uint8_t art[1600000] __attribute__((aligned(8)));
static uint16_t pixels[480 * 480], view[PREVIEW_PIXELS];

EXPORT(art_ptr) uint8_t *art_ptr(void) {
    return art;
}
EXPORT(screen_ptr) uint16_t *screen_ptr(void) {
    return pixels;
}
EXPORT(language) int language(void) {
    return state.language;
}
EXPORT(restore_language) void restore_language(int saved) {
    state.language = ui_language_from_pref((uint8_t)saved);
    state.dirty = true;
}
EXPORT(page) int page(void) {
    return state.page;
}
EXPORT(sheet_type) int sheet_type(void) {
    return state.overlay;
}
EXPORT(brightness) int brightness(void) {
    return state.asleep ? 20 : state.light;
}
EXPORT(volume) int volume(void) {
    return state.volume;
}
EXPORT(touch) int touch(int ms, int down, int x, int y) {
    return pet_touch(&state, ms, down, x, y);
}
EXPORT(cancel_touch) void cancel_touch(void) {
    pet_cancel_touch(&state);
    state.down = false;
}
EXPORT(physical) int physical(int ms, int down) {
    return pet_key(&state, ms, down);
}
EXPORT(reset) void reset(int ms) {
    pet_load_art(art);
    pet_init(&state, ms, 65, 96);
    state.hour = 16;
    state.minute = 28;
}
// A fictional landscape on a postcard, used only by the host simulator.
static int mix(int a, int b, int alpha) {
    if (alpha > 255)
        alpha = 255;
    if (alpha < 0)
        alpha = 0;
    return (a * (255 - alpha) + b * alpha) / 255;
}
static unsigned tint(unsigned a, unsigned b, int alpha) {
    unsigned r = mix(a >> 16, b >> 16, alpha);
    unsigned g = mix((a >> 8) & 255, (b >> 8) & 255, alpha);
    unsigned bl = mix(a & 255, b & 255, alpha);
    return (r << 16) | (g << 8) | bl;
}
static void scenery(int time) {
    unsigned seed = 77;
    int w = state.landscape ? 400 : 300, h = state.landscape ? 300 : 400;
    for (int col = 0; col < w; col++) {
        int i = col * 300 / w;
        int hill = 187 + 21 * sinf(i * .024f) + 6 * sinf(.063f * i);
        int cliff = 166 + i * 46 / 100 + 13 * sinf(.055f * i);
        int right = 149 + (300 - i) * 69 / 100 + 12 * cosf(i * .079f);
        for (int row = 0; row < h; row++) {
            int j = row * 400 / h;
            seed = seed * 1103515245u + 12345;
            int noise = (seed >> 25) - 62;
            unsigned c = tint(0x5b9baf, 0xffdca5, j * 255 / 205);
            if ((i - 176) * (i - 176) + (j - 144) * (j - 144) < 42 * 42)
                c = 0xfff6c2;
            if (j > hill)
                c = 0x778e94;
            if (j > cliff)
                c = 0x49737d;
            if (j > right)
                c = 0x335967;
            if (j >= 228) {
                c = tint(0x7db8ae, 0x114450, (j - 228) * 255 / 172);
                int sun = 255 - abs(i - 176) * 4 - (j - 228);
                int wave = (int)(48 * sinf(j * .86f + i * .032f + time * .001f) + noise);
                if (sun > 0)
                    c = tint(c, 0xffd886, sun / 2 + wave);
                if (wave > 72)
                    c = tint(c, 0xfffbe6, 52);
            }
            int x = i - 145 - (int)(8 * sinf(time * .0008f));
            int y = j - 278 - (int)(2 * cosf(time * .002f));
            if (y > -73 && y < 0) {
                if (x >= 2 && x < (y + 74) * .34f + 1)
                    c = 0xf7e2ad;
                if (x < 0 && x > -(y + 68) * .5f)
                    c = 0xfff8e6;
            }
            if (y >= 4 && y < 12 && x > -36 + y && x < 34 - y)
                c = 0x432e32;
            c = tint(c, noise < 0 ? 0 : 0xfff7d0, abs(noise) / 5);
            view[row * w + col] = (uint16_t)(((c >> 8) & 0xf800) | ((c >> 5) & 2016) | ((c >> 3) & 31));
        }
    }
}
EXPORT(change) void change(int page, int ms) {
    const char *detail = "";
    switch (page) {
    case UI_FIRST_WIFI:
    case UI_WIFI:
        detail = "MyBot-AC2F19\nhttp://192.168.4.1";
        break;
    case UI_PAIR:
        detail = "035827";
        break;
    case UI_WAIT:
        detail = ui_text(state.language, TXT_WIFI_CONNECTING);
        break;
    case UI_STOPPING:
        detail = ui_text(state.language, TXT_ENDING);
        break;
    case UI_NOTICE:
        detail = ui_text(state.language, TXT_CHECK_CAMERA);
        break;
    case UI_ERROR:
        detail = ui_text(state.language, TXT_NETWORK_RETRY);
        break;
    }
    pet_show(&state, page, detail, ms);
}
EXPORT(render) void render(int ms, int input, int output, int hour, int minute) {
    state.hour = hour;
    state.minute = minute;
    if (pet_live(&state)) {
        agent_activity_t next = (ms % 6400) < 2800   ? AGENT_SPEAKING
                                : (ms % 6400) < 5200 ? AGENT_LISTENING
                                                     : AGENT_THINKING;
        if (next != state.activity)
            pet_signal(
                &state,
                (agent_state_event_t){.kind = next, .active = true, .timestamp = (uint64_t)ms + 1},
                (uint32_t)ms);
    }
    pet_audio(&state, (uint32_t)ms, input, output);
    if (pet_video(&state) && state.page != UI_VIDEO_START) {
        if (!state.has_frame || ((uint32_t)ms - state.last_frame) > 120) {
            scenery(ms);
            state.last_frame = ms;
        }
        state.has_frame = true;
    }
    pet_tick(&state, ms);
    pet_render(&state, ms, view, pixels);
}
#ifndef __wasm__
int main(int argc, char **argv) {
    if (argc != 4 && argc != 5)
        return 1;
    FILE *assets = fopen(argv[1], "rb");
    if (!assets)
        return 2;
    size_t count = fread(art, 1, sizeof art, assets);
    if (!count || count >= sizeof art)
        return 3;
    fclose(assets);
    int mode = atoi(argv[2]);
    reset(1400);
    if (argc == 5)
        restore_language(atoi(argv[4]));
    change(mode >= 20 ? UI_READY : mode, 1510);
    if (mode == 20) {
        touch(1700, 1, 350, 390);
        touch(1800, 0, 350, 390);
    }
    if (mode == 21) {
        touch(1700, 1, 425, 45);
        touch(1800, 0, 425, 45);
    }
    if (mode == 22) {
        touch(1700, 1, 166, 168);
        touch(1800, 0, 166, 168);
    }
    if (mode == 23)
        change(UI_VOICE, 1700);
    if (mode == 24) {
        change(UI_OBSERVING, 1700);
        touch(1750, 1, 362, 292);
        touch(1850, 0, 362, 292);
    }
    if (mode == 26) {
        touch(1700, 1, 425, 45);
        touch(1800, 0, 425, 45);
        touch(1900, 1, 211, NETWORK_Y);
        touch(2000, 0, 211, NETWORK_Y);
    }
    if (mode == 27) {
        change(UI_VOICE, 1700);
        touch(1850, 1, 379, 397);
        touch(1950, 0, 379, 397);
    }
    if (mode == 28) {
        state.landscape = true;
        change(UI_OBSERVING, 1700);
    }
    render(mode == 22 ? 2210 : mode == 25 ? 72500 : 2809, 48, mode == 23 ? 64 : 0, 16, 28);
    FILE *out = fopen(argv[3], "wb");
    if (!out)
        return 4;
    fwrite(pixels, 1, sizeof pixels, out);
    fclose(out);
    return 0;
}
#endif
