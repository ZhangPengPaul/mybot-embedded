// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "board.h"

// This model is mutated only by the display task. It is also the simulator's model.
typedef enum {
    PET_NONE,
    PET_VOICE,
    PET_VISION,
    PET_STOP,
    PET_WIFI,
    PET_MUTE,
    PET_VOLUME,
    PET_BRIGHTNESS,
    PET_DISMISS,
    PET_LANGUAGE
} pet_event_t;
typedef enum { SHEET_NONE, SHEET_CONSENT, SHEET_SETTINGS, SHEET_NETWORK, SHEET_VOLUME } sheet_t;
typedef enum {
    HIT_NONE,
    HIT_PET,
    HIT_LOOK,
    HIT_VOICE,
    HIT_VIDEO,
    HIT_SETTINGS,
    HIT_BACK,
    HIT_OK,
    HIT_MUTE,
    HIT_STOP,
    HIT_SOUND,
    HIT_LEVEL,
    HIT_LIGHT,
    HIT_NETWORK,
    HIT_DISMISS,
    HIT_WIFI,
    HIT_ENGLISH,
    HIT_CHINESE
} hit_t;
typedef struct {
    screen_state_t page;
    ui_language_t language;
    sheet_t overlay;
    char detail[128];
    uint32_t entered, started, last_input, pet_at, touch_at, pressed_at, video_at, duration;
    uint32_t last_frame, speech_start, last_voice;
    bool talking, arming;
    bool rtm, pondering;
    agent_activity_t activity;
    uint64_t last_signal[4], latest_start;
    uint32_t activity_since;
    int look_x, look_y, volume, light, input, output;
    int hour, minute;
    bool down, held, ignore_key, muted, asleep, has_frame, landscape, dirty;
    hit_t hit;
    int before_slide;
    uint8_t qr[240];
} pet_ui_t;

// Slider centers and language switch bounds are shared by drawing and hit testing.
enum {
    SCREEN_EDGE = 480,
    VOLUME_Y = 139,
    BRIGHTNESS_Y = 225,
    LANGUAGE_X = 36,
    LANGUAGE_Y = 300,
    LANGUAGE_W = 408,
    LANGUAGE_H = 62,
    NETWORK_Y = 410,
    SETUP_LANGUAGE_X = 375,
    SETUP_LANGUAGE_Y = 50
};
void pet_init(pet_ui_t *s, uint32_t now, int vol, int light);
void pet_show(pet_ui_t *s, screen_state_t page, const char *detail, uint32_t now);
bool pet_video(const pet_ui_t *s);
bool pet_live(const pet_ui_t *s);
bool pet_busy(const pet_ui_t *s);
void pet_signal(pet_ui_t *s, agent_state_event_t ev, uint32_t now);
void pet_audio(pet_ui_t *s, uint32_t now, int mic, int playback);
const char *pet_caption(const pet_ui_t *s);
void pet_tick(pet_ui_t *s, uint32_t now);
pet_event_t pet_touch(pet_ui_t *s, uint32_t now, bool down, int x, int y);
void pet_cancel_touch(pet_ui_t *s);
pet_event_t pet_key(pet_ui_t *s, uint32_t now, bool down);
void pet_render(const pet_ui_t *s, uint32_t now, const uint16_t *preview, uint16_t *rgb565);
void pet_load_art(const uint8_t *art);
