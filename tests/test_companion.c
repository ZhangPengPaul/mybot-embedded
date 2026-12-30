// SPDX-License-Identifier: Apache-2.0
#include "companion.h"
#include "agent_state.h"
#include "frame.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static pet_ui_t s;
static uint32_t ms = 200;
static void tap(int x, int y, pet_event_t expect) {
    assert(pet_touch(&s, ms += 100, true, x, y) == PET_NONE);
    assert(pet_touch(&s, ms += 80, false, x, y) == expect);
}
static void show(screen_state_t page, const char *text) {
    pet_show(&s, page, text, ms += 200);
}
static void check_actions(void) {
    pet_init(&s, ms, 65, 85);
    show(UI_READY, "");
    tap(248, 164, PET_NONE);
    assert(s.pet_at == ms);
    // Sliding off a button or leaving its target must never grant consent.
    assert(!pet_touch(&s, ms += 100, true, 340, 395));
    assert(!pet_touch(&s, ms += 100, true, 116, 395));
    assert(!pet_touch(&s, ms += 100, false, 116, 395));
    assert(s.overlay == SHEET_NONE);
    tap(351, 396, PET_NONE);
    assert(s.overlay == SHEET_CONSENT);
    // A server poll must not dismiss an in-progress confirmation.
    show(UI_READY, "");
    assert(s.overlay == SHEET_CONSENT);
    tap(120, 398, PET_NONE);
    assert(s.overlay == SHEET_NONE);
    tap(130, 397, PET_VOICE);
    show(UI_CONNECTING, "");
    tap(240, 396, PET_STOP);
    show(UI_READY, "");
    tap(351, 395, PET_NONE);
    tap(337, 397, PET_VISION);
    show(UI_VIDEO_START, "");
    assert(pet_video(&s));
    show(UI_CAMERA, "");
    tap(128, 194, PET_NONE);
    assert(s.touch_at == ms);
    tap(364, 292, PET_MUTE);
    assert(s.muted);
    uint32_t began = s.started;
    show(UI_OBSERVING, "");
    show(UI_DEGRADED, "");
    assert(pet_video(&s) && began == s.started && s.muted);
    tap(364, 292, PET_MUTE);
    assert(!s.muted);
    tap(400, 398, PET_STOP);
    show(UI_STOPPING, "");
    assert(!pet_video(&s));
    show(UI_READY, "");
    tap(425, 50, PET_NONE);
    assert(s.overlay == SHEET_SETTINGS);
    tap(87, VOLUME_Y, PET_VOLUME);
    assert(s.volume <= 15);
    tap(366, BRIGHTNESS_Y, PET_BRIGHTNESS);
    assert(s.light > 70);
    tap(218, NETWORK_Y, PET_NONE);
    assert(s.overlay == SHEET_NETWORK);
    tap(337, 397, PET_WIFI);
    show(UI_WIFI, "MyBot-ABC123\nhttp://192.168.4.1");
    tap(180, 180, PET_NONE);
    show(UI_PAIR, "024568");
    tap(350, 395, PET_NONE);
    show(UI_READY, "");
    ms += 65000;
    pet_tick(&s, ms);
    assert(s.asleep);
    tap(133, 397, PET_NONE);
    assert(!s.asleep);
    tap(133, 397, PET_VOICE);
    show(UI_VOICE, "");
    tap(100, 398, PET_MUTE);
    show(UI_STOPPING, "");
    show(UI_READY, "");
    assert(!s.muted);
    assert(pet_key(&s, ms += 200, true) == PET_NONE);
    assert(pet_key(&s, ms += 100, false) == PET_VOICE);
    show(UI_READY, "");
    assert(pet_key(&s, ms += 200, true) == PET_NONE);
    assert(pet_key(&s, ms += 3100, true) == PET_NONE);
    assert(pet_key(&s, ms += 150, false) == PET_NONE);
    assert(s.overlay == SHEET_NETWORK);
    show(UI_VOICE, "");
    assert(pet_key(&s, ms += 300, true) == PET_STOP);
    show(UI_READY, "");
    assert(pet_key(&s, ms += 300, false) == PET_NONE);
}
static void check_preview(void) {
    enum { W = 640, H = 480, STRIDE = W * 2 + 8 };
    static uint8_t src[STRIDE * H];
    static uint16_t out[PREVIEW_PIXELS + 1];
    const uint8_t red[] = {90, 81, 240, 81}, blue[] = {240, 41, 110, 41};
    for (unsigned y = 0; y < H; y++)
        for (unsigned x = 0; x < W; x += 2)
            memcpy(src + STRIDE * y + x * 2, x < W / 2 ? red : blue, 4);
    out[PREVIEW_PIXELS] = 0x55aa;
    assert(frame_preview(src, sizeof src, STRIDE, true, out, PREVIEW_PIXELS));
    assert((out[0] & 31) >= 28 && (out[0] >> 11) < 4);
    assert((out[PREVIEW_PIXELS - 1] >> 11) >= 28 && (out[PREVIEW_PIXELS - 1] & 31) < 4);
    assert(out[PREVIEW_PIXELS] == 0x55aa);
    assert(frame_preview(src, sizeof src, STRIDE, false, out, PREVIEW_PIXELS));
    assert((out[0] >> 11) >= 28 && (out[399] & 31) >= 28);
    assert(!frame_preview(src, sizeof src - 1, STRIDE, true, out, PREVIEW_PIXELS));
    assert(!frame_preview(src, sizeof src, STRIDE, true, out, PREVIEW_PIXELS - 1));
    assert(!frame_preview(src, sizeof src, 0, false, out, PREVIEW_PIXELS));
}
static void check_transitions(void) {
    pet_init(&s, ms, 65, 88);
    show(UI_FIRST_WIFI, "MyBot-ABCDEF\nhttp://192.168.4.1");
    assert(s.qr[0] >= 21 && s.qr[0] <= 33);
    tap(228, 441, PET_NONE);
    show(UI_READY, "");
    tap(340, 395, PET_NONE);
    assert(s.overlay == SHEET_CONSENT);
    ms += 30001;
    pet_tick(&s, ms);
    assert(s.overlay == SHEET_NONE && !pet_video(&s));
    tap(340, 395, PET_NONE);
    assert(pet_touch(&s, ms += 100, true, 317, 390) == PET_NONE);
    // A failed touch read or a transition during a press cannot grant camera consent.
    pet_cancel_touch(&s);
    assert(pet_touch(&s, ms += 200, false, 317, 390) == PET_NONE);
    assert(!pet_touch(&s, ms += 100, true, 317, 390));
    show(UI_WAIT, "正在连接");
    assert(!pet_touch(&s, ms += 100, false, 317, 390));
    show(UI_VIDEO_START, "");
    show(UI_OBSERVING, "");
    s.has_frame = true;
    s.last_frame = ms;
    pet_tick(&s, ms += 851);
    assert(!s.has_frame);
    tap(439, 297, PET_NONE);
    assert(s.overlay == SHEET_VOLUME);
    assert(!pet_touch(&s, ms += 80, true, 274, 298));
    assert(s.volume > 90);
    pet_cancel_touch(&s);
    assert(s.volume == 65);
    assert(!pet_touch(&s, ms += 100, false, 274, 298));
    ms += 3300;
    pet_tick(&s, ms);
    assert(s.overlay == SHEET_NONE);
    s.has_frame = true;
    show(UI_STOPPING, "");
    assert(!s.has_frame && !s.muted);
    show(UI_BYE, "");
    tap(280, 225, PET_DISMISS);
    show(UI_READY, "");
    ms = UINT32_MAX - 700;
    s.last_input = ms;
    pet_tick(&s, ms += 1300);
    assert(!s.asleep);
    pet_tick(&s, ms += 60001);
    assert(s.asleep);
    assert(!pet_key(&s, ms += 100, true));
    assert(!pet_key(&s, ms += 200, false));
    assert(!s.asleep);
}
static void check_languages(void) {
    pet_init(&s, ms, 65, 82);
    assert(s.language == UI_ENGLISH);
    assert(ui_language_from_pref(0) == UI_ENGLISH);
    assert(ui_language_from_pref(1) == UI_CHINESE);
    assert(ui_language_from_pref(255) == UI_ENGLISH);
    for (int i = 0; i < TXT_COUNT; i++) {
        const char *en = ui_text(UI_ENGLISH, i), *zh = ui_text(UI_CHINESE, i);
        assert(en && *en && zh && *zh);
        assert(strlen(en) < sizeof s.detail && strlen(zh) < sizeof s.detail);
    }
    assert(!strcmp(ui_text(UI_ENGLISH, TXT_MORNING), "Good morning"));
    assert(!strcmp(ui_text(UI_CHINESE, TXT_MORNING), "早上好"));
    assert(!strcmp(ui_text(UI_ENGLISH, TXT_ENDING), "Ending call"));
    assert(!strcmp(ui_text(UI_CHINESE, TXT_ENDING), "正在结束对话"));
    assert(!strcmp(ui_text((ui_language_t)77, TXT_SETTINGS), "Settings"));
    assert(!strcmp(ui_text(UI_CHINESE, TXT_COUNT), ""));

    show(UI_FIRST_WIFI, "MyBot-ABCDEF\nhttp://192.168.4.1");
    uint8_t qr[sizeof s.qr];
    memcpy(qr, s.qr, sizeof qr);
    tap(SETUP_LANGUAGE_X, SETUP_LANGUAGE_Y, PET_LANGUAGE);
    assert(s.language == UI_CHINESE && s.page == UI_FIRST_WIFI);
    assert(!memcmp(s.qr, qr, sizeof qr));
    assert(!strcmp(s.detail, "MyBot-ABCDEF\nhttp://192.168.4.1"));
    show(UI_PAIR, "035827");
    tap(SETUP_LANGUAGE_X, SETUP_LANGUAGE_Y, PET_LANGUAGE);
    assert(s.language == UI_ENGLISH && s.page == UI_PAIR && !strcmp(s.detail, "035827"));

    show(UI_READY, "");
    tap(426, 48, PET_NONE);
    assert(s.overlay == SHEET_SETTINGS);
    tap(137, 330, PET_NONE); // Selecting the current language must not write NVS.
    assert(!pet_touch(&s, ms += 60, true, 340, 330));
    assert(!pet_touch(&s, ms += 60, true, 124, 330));
    assert(!pet_touch(&s, ms += 60, false, 124, 330));
    assert(s.language == UI_ENGLISH);
    assert(!pet_touch(&s, ms += 60, true, 340, 330));
    pet_cancel_touch(&s);
    assert(!pet_touch(&s, ms += 60, false, 340, 330));
    assert(s.language == UI_ENGLISH);
    tap(340, 330, PET_LANGUAGE);
    assert(s.language == UI_CHINESE && s.overlay == SHEET_SETTINGS);
    assert(s.volume == 65 && s.light == 82);
    tap(340, 330, PET_NONE);
    show(UI_READY, ""); // A polling update cannot dismiss settings.
    assert(s.language == UI_CHINESE && s.overlay == SHEET_SETTINGS);
    tap(52, 46, PET_NONE);
    tap(354, 390, PET_NONE);
    assert(s.overlay == SHEET_CONSENT && !pet_busy(&s));
    tap(332, 394, PET_VISION);
    show(UI_OBSERVING, "");
    assert(!strcmp(pet_caption(&s), "我在听"));
    tap(363, 290, PET_MUTE);
    assert(!strcmp(pet_caption(&s), "已静音"));
    show(UI_STOPPING, "");
    show(UI_READY, "");
    tap(425, 46, PET_NONE);
    tap(133, 332, PET_LANGUAGE);
    assert(s.language == UI_ENGLISH && s.overlay == SHEET_SETTINGS);
    tap(220, NETWORK_Y, PET_NONE);
    assert(s.overlay == SHEET_NETWORK);
    tap(110, 400, PET_NONE);
    tap(53, 49, PET_NONE);
    show(UI_VOICE, "");
    assert(!strcmp(pet_caption(&s), "Listening"));
    tap(101, 399, PET_MUTE);
    assert(!strcmp(pet_caption(&s), "Muted"));
}
static void check_dialogue(void) {
    pet_init(&s, ms, 65, 84);
    s.language = UI_CHINESE;
    show(UI_CAMERA, "");
    // Even full-range local noise changes may only affect animation.
    for (int i = 0; i < 100; i++) {
        pet_audio(&s, ms += 60, i % 2 ? 9 : 8, 0);
        assert(!strcmp(pet_caption(&s), "我在听"));
    }
    pet_audio(&s, ms += 60, 100, 90);
    pet_audio(&s, ms += 60, 0, 0);
    assert(!s.talking);
    for (int i = 0; i < 4; i++)
        pet_audio(&s, ms += 60, 0, 35);
    assert(!strcmp(pet_caption(&s), "说话中"));
    show(UI_OBSERVING, "");
    pet_audio(&s, ms += 380, 0, 0);
    assert(s.talking);
    pet_audio(&s, ms += 50, 0, 6);
    tap(363, 290, PET_MUTE);
    assert(!strcmp(pet_caption(&s), "已静音"));
    tap(363, 290, PET_MUTE);
    assert(s.talking);
    pet_audio(&s, ms += 380, 100, 0);
    assert(!strcmp(pet_caption(&s), "我在听"));
    // Voice and video share the same gate and cannot leak state on a restart.
    show(UI_STOPPING, "");
    show(UI_VOICE, "");
    assert(!s.talking && !s.muted && !s.arming);
    ms = UINT32_MAX - 90;
    for (int i = 0; i < 5; i++)
        pet_audio(&s, ms += 60, 0, 12);
    assert(s.talking);
    pet_audio(&s, ms += 850, 0, 0);
    assert(!s.talking);
    for (int i = 0; i < 4; i++)
        pet_audio(&s, ms += 60, 0, 12);
    show(UI_STOPPING, "");
    show(UI_CAMERA, "");
    assert(!s.talking && s.output == 0);
}

static void check_rtm(void) {
    pet_init(&s, ms, 65, 80);
    s.language = UI_CHINESE;
    show(UI_VIDEO_START, "");
    const char *msg = "{\"event_id\":\"example\",\"event_type\":\"state.speaking\",\"event_ms\":"
                      "1798525905586,\"payload\":{\"value\":true,\"timestamp\":1798525905580}}";
    agent_state_event_t event;
    assert(!agent_state_parse("other", "A", "room", "A", msg, strlen(msg), &event));
    assert(!agent_state_parse("room", "B", "room", "A", msg, strlen(msg), &event));
    assert(!agent_state_parse("room", "A", "room", "A", msg, strlen(msg) - 1, &event));
    assert(!agent_state_parse("room", "A", "room", "A", msg, 620, &event));
    assert(agent_state_parse("room", "A", "room", "A", msg, strlen(msg), &event));
    assert(event.timestamp == 1798525905580ull && event.active && event.kind == AGENT_SPEAKING);
    pet_signal(&s, event, ms);
    show(UI_OBSERVING, "");
    assert(!strcmp(pet_caption(&s), "说话中"));
    // Actual order at a barge-in: listening starts before speaking ends.
    pet_signal(&s, (agent_state_event_t){1798525920572ull, AGENT_LISTENING, true}, ms += 80);
    pet_signal(&s, (agent_state_event_t){1798525920620ull, AGENT_SPEAKING, false}, ms += 40);
    assert(s.activity == AGENT_LISTENING);
    pet_signal(&s, (agent_state_event_t){1798525921278ull, AGENT_LISTENING, false}, ms += 650);
    pet_signal(&s, (agent_state_event_t){1798525921514ull, AGENT_THINKING, true}, ms += 236);
    pet_tick(&s, ms += 210);
    assert(!strcmp(pet_caption(&s), "思考中"));
    pet_signal(&s, (agent_state_event_t){1798525922614ull, AGENT_SPEAKING, true}, ms += 890);
    pet_signal(&s, (agent_state_event_t){1798525923243ull, AGENT_THINKING, false}, ms += 629);
    pet_signal(&s, (agent_state_event_t){1798525921514ull, AGENT_THINKING, true}, ms += 2);
    assert(s.activity == AGENT_SPEAKING);
    assert(!strcmp(pet_caption(&s), "说话中"));
    tap(365, 294, PET_MUTE);
    assert(!strcmp(pet_caption(&s), "已静音"));
    tap(365, 294, PET_MUTE);
    pet_tick(&s, ms += 91000);
    assert(!s.rtm && !strcmp(pet_caption(&s), "我在听"));
    show(UI_STOPPING, "");
    pet_signal(&s, event, ms += 500);
    assert(!s.rtm);
    show(UI_VOICE, "");
    assert(!s.rtm && !s.talking);
}
int main(void) {
    check_actions();
    check_preview();
    check_transitions();
    check_languages();
    check_dialogue();
    check_rtm();
    puts("OK: English/Chinese switching, companion input, privacy, screens, volume, wake, buttons and "
         "UYVY viewfinder");
}
