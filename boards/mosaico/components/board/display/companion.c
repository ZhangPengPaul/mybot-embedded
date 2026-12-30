// SPDX-License-Identifier: Apache-2.0
#include "companion.h"
#include "qr/qrcodegen.h"
#include <string.h>
#include <stdio.h>

bool pet_video(const pet_ui_t *s) {
    return s->page == UI_VIDEO_START || s->page == UI_CAMERA || s->page == UI_OBSERVING ||
           s->page == UI_DEGRADED;
}
bool pet_live(const pet_ui_t *s) {
    return s->page == UI_VOICE || (pet_video(s) && s->page != UI_VIDEO_START);
}
bool pet_busy(const pet_ui_t *s) {
    return pet_live(s) || s->page == UI_CONNECTING || s->page == UI_VIDEO_START;
}
void pet_init(pet_ui_t *s, uint32_t now, int vol, int light) {
    *s = (pet_ui_t){.page = UI_BOOT,
                    .language = UI_ENGLISH,
                    .entered = now,
                    .last_input = now,
                    .volume = vol,
                    .light = light,
                    .hour = -1,
                    .minute = -1,
                    .dirty = true};
}
static void sheet(pet_ui_t *s, sheet_t overlay, uint32_t now) {
    s->overlay = overlay;
    s->last_input = s->entered = now;
    s->dirty = true;
}
static void hotspot(pet_ui_t *s) {
    char payload[68];
    int n = (int)strcspn(s->detail, "\n");
    if (n <= 0 || n > 32)
        return;
    snprintf(payload, sizeof payload, "WIFI:T:nopass;S:%.*s;;", n, s->detail);
    uint8_t work[qrcodegen_BUFFER_LEN_FOR_VERSION(4)];
    if (!qrcodegen_encodeText(payload, work, s->qr, qrcodegen_Ecc_MEDIUM, 1, 4, qrcodegen_Mask_AUTO,
                              true))
        s->qr[0] = 0;
}
void pet_show(pet_ui_t *s, screen_state_t page, const char *detail, uint32_t now) {
    if (!detail)
        detail = "";
    if (s->page == page && !strcmp(s->detail, detail))
        return;
    bool was_live = pet_live(s), was_video = pet_video(s), same = page == s->page;
    screen_state_t old = s->page;
    s->page = page;
    size_t length = strlen(detail);
    if (length >= sizeof s->detail)
        length = sizeof s->detail - 1;
    memcpy(s->detail, detail, length);
    s->detail[length] = 0;
    s->dirty = true;
    if (was_video && !pet_video(s)) {
        s->has_frame = false;
        s->last_frame = s->touch_at = 0;
    }
    if (!was_video && pet_video(s))
        s->video_at = now;
    if (was_live && !pet_live(s))
        s->duration = (now - s->started) / 1000;
    if (!was_live && pet_live(s))
        s->started = now;
    if (!pet_busy(s)) {
        s->muted = false;
        s->input = s->output = 0;
        s->talking = s->arming = false;
        s->rtm = s->pondering = false;
        s->activity = AGENT_QUIET;
        s->latest_start = 0;
        memset(s->last_signal, 0, sizeof s->last_signal);
    }
    if (was_video && pet_video(s) && old != UI_VIDEO_START)
        return; // Same buttons across heartbeats.
    if (!same) {
        pet_cancel_touch(s);
        if (s->held)
            s->ignore_key = true;
        s->asleep = false;
        sheet(s, SHEET_NONE, now);
        s->pet_at = 0;
    }
    if (page == UI_WIFI || page == UI_FIRST_WIFI) {
        s->qr[0] = 0;
        hotspot(s);
    }
}
// The three RTM flags are independent. A newer start supersedes an older
// phase. Its late "false" must not clear the phase that took over.
void pet_signal(pet_ui_t *s, agent_state_event_t ev, uint32_t now) {
    if (!pet_busy(s) || ev.kind < AGENT_LISTENING || ev.kind > AGENT_SPEAKING ||
        ev.timestamp <= s->last_signal[ev.kind])
        return;
    s->last_signal[ev.kind] = ev.timestamp;
    if (ev.active) {
        if (ev.timestamp < s->latest_start)
            return;
        s->latest_start = ev.timestamp;
    } else if (s->activity != ev.kind)
        return;
    agent_activity_t next = ev.active ? ev.kind : AGENT_QUIET;
    if (next != s->activity || !s->rtm)
        s->activity_since = now;
    s->rtm = true;
    s->activity = next;
    s->arming = false;
    s->talking = next == AGENT_SPEAKING;
    if (next != AGENT_THINKING)
        s->pondering = false;
    s->dirty = true;
}
// Meters animate on each sample. Only sustained remote speech can change
// the caption. Hysteresis bridges syllable gaps and suppresses short clicks.
enum { SPEECH_ENTER = 7, SPEECH_KEEP = 3, SPEECH_START_MS = 160, SPEECH_HOLD_MS = 650 };
void pet_audio(pet_ui_t *s, uint32_t now, int mic, int playback) {
    if (!pet_live(s))
        return;
    s->input = s->muted ? 0 : (mic >= s->input ? mic : s->input * 2 / 3);
    s->output = playback >= s->output ? playback : s->output * 2 / 3;
    if (s->rtm)
        return;
    if (s->talking) {
        if (playback >= SPEECH_KEEP)
            s->last_voice = now;
        else if (now - s->last_voice >= SPEECH_HOLD_MS)
            s->talking = false;
        return;
    }
    if (playback < SPEECH_ENTER) {
        s->arming = false;
        return;
    }
    if (!s->arming || now - s->last_voice > 140) {
        s->speech_start = now;
        s->arming = true;
    }
    s->last_voice = now;
    if (now - s->speech_start >= SPEECH_START_MS) {
        s->talking = true;
        s->arming = false;
    }
}
const char *pet_caption(const pet_ui_t *s) {
    if (s->muted)
        return ui_text(s->language, TXT_MUTED);
    if (s->pondering)
        return ui_text(s->language, TXT_THINKING);
    return s->talking ? ui_text(s->language, TXT_SPEAKING) : ui_text(s->language, TXT_LISTENING);
}
void pet_tick(pet_ui_t *s, uint32_t now) {
    if (s->rtm) {
        uint32_t age = now - s->activity_since;
        // Debounce short thinking events. A dropped end must not stick forever.
        uint32_t ttl = s->activity == AGENT_SPEAKING    ? 90000
                       : s->activity == AGENT_THINKING  ? 12000
                       : s->activity == AGENT_LISTENING ? 30000
                                                        : 1800;
        if (age >= ttl) {
            s->rtm = s->talking = s->arming = s->pondering = false;
            s->activity = AGENT_QUIET;
            s->dirty = true;
        } else if (s->activity == AGENT_THINKING && !s->pondering && age >= 170) {
            s->pondering = s->dirty = true;
        }
    }
    if (!s->down && !s->held) {
        if (s->overlay == SHEET_VOLUME && now - s->last_input >= 3200)
            sheet(s, SHEET_NONE, now);
        if (s->overlay != SHEET_NONE && now - s->last_input >= 30000)
            sheet(s, SHEET_NONE, now);
        if (s->page == UI_READY && s->overlay == SHEET_NONE && !s->asleep &&
            now - s->last_input >= 60000) {
            s->asleep = true;
            s->dirty = true;
        }
    }
    if (s->has_frame && now - s->last_frame > 850) {
        s->has_frame = false;
        s->dirty = true;
    }
}
static hit_t pick(const pet_ui_t *s, int x, int y) {
    if (x < 0 || y < 0 || x >= 480 || y >= 480)
        return HIT_NONE;
    if (s->overlay == SHEET_CONSENT || s->overlay == SHEET_NETWORK) {
        if (y >= 348 && y <= 446) {
            if (x >= 25 && x < 190)
                return HIT_BACK;
            if (x >= 205 && x <= 456)
                return HIT_OK;
        }
        return HIT_NONE;
    }
    if (s->overlay == SHEET_SETTINGS) {
        if (y < 89 && x < 111)
            return HIT_BACK;
        if (x >= 26 && x <= 454) {
            if (y >= VOLUME_Y - 28 && y <= VOLUME_Y + 29)
                return HIT_LEVEL;
            if (y >= BRIGHTNESS_Y - 28 && y <= BRIGHTNESS_Y + 29)
                return HIT_LIGHT;
            if (x >= LANGUAGE_X && x < LANGUAGE_X + LANGUAGE_W && y >= LANGUAGE_Y &&
                y < LANGUAGE_Y + LANGUAGE_H)
                return x < SCREEN_EDGE / 2 ? HIT_ENGLISH : HIT_CHINESE;
            if (y >= NETWORK_Y - 34 && y <= NETWORK_Y + 34)
                return HIT_NETWORK;
        }
        return HIT_NONE;
    }
    if (s->page == UI_READY) {
        if (x >= 378 && y < 102)
            return HIT_SETTINGS;
        if (y >= 345 && y <= 449) {
            if (x >= 22 && x < 231)
                return HIT_VOICE;
            if (x >= 248 && x <= 458)
                return HIT_VIDEO;
        }
        return y < 340 ? HIT_PET : HIT_NONE;
    }
    if ((s->page == UI_PAIR || s->page == UI_WIFI || s->page == UI_FIRST_WIFI) &&
        x >= SETUP_LANGUAGE_X - 66 && x <= SETUP_LANGUAGE_X + 66 && y >= SETUP_LANGUAGE_Y - 32 &&
        y <= SETUP_LANGUAGE_Y + 32)
        return s->language == UI_ENGLISH ? HIT_CHINESE : HIT_ENGLISH;
    if (s->page == UI_NOTICE || s->page == UI_BYE)
        return HIT_DISMISS;
    if (s->page == UI_WAIT && y > 328 && y < 447)
        return HIT_WIFI;
    if (s->page == UI_WIFI && y >= 414)
        return HIT_WIFI;
    if (!pet_busy(s))
        return HIT_NONE;
    if (pet_video(s) && !s->landscape) {
        if (x >= 332 && y >= 348 && y < 456)
            return HIT_STOP;
        if (pet_live(s) && x >= 326 && y >= 246 && y < 339)
            return x < 402 ? HIT_MUTE : HIT_SOUND;
    } else if (y >= 344 && y < 452) {
        if (x >= 166 && x < 314)
            return HIT_STOP;
        if (pet_live(s) && x >= 40 && x < 160)
            return HIT_MUTE;
        if (pet_live(s) && x >= 321 && x < 451)
            return HIT_SOUND;
    }
    if (s->overlay == SHEET_VOLUME) {
        if (y >= 240 && y <= 330 && x > 18 && x < (pet_video(s) && !s->landscape ? 320 : 462))
            return HIT_LEVEL;
        return HIT_BACK;
    }
    if (pet_video(s) && x < (s->landscape ? 391 : 320) && y >= 45 && y <= (s->landscape ? 338 : 450))
        return HIT_LOOK;
    return HIT_PET;
}
static int slide(pet_ui_t *s, hit_t id, int x) {
    int l = 54, r = s->overlay == SHEET_VOLUME && pet_video(s) && !s->landscape ? 282 : 426;
    int pct = (x - l) * 100 / (r - l);
    if (pct > 100)
        pct = 100;
    if (pct < (id == HIT_LIGHT ? 10 : 0))
        pct = id == HIT_LIGHT ? 10 : 0;
    if (id == HIT_LIGHT)
        s->light = pct;
    else
        s->volume = pct;
    s->dirty = true;
    return pct;
}
void pet_cancel_touch(pet_ui_t *s) {
    if (s->hit == HIT_LEVEL)
        s->volume = s->before_slide;
    if (s->hit == HIT_LIGHT)
        s->light = s->before_slide;
    s->hit = HIT_NONE;
    s->dirty = true;
}
static bool wake(pet_ui_t *s, uint32_t now) {
    s->last_input = now;
    if (!s->asleep)
        return false;
    s->asleep = false;
    s->dirty = true;
    s->pet_at = now;
    return true;
}
pet_event_t pet_touch(pet_ui_t *s, uint32_t now, bool down, int x, int y) {
    if (!s->down && !down)
        return PET_NONE;
    if (down && !s->down) {
        s->down = true;

        s->hit = wake(s, now) ? HIT_NONE : pick(s, x, y);
        s->before_slide = s->hit == HIT_LIGHT ? s->light : s->volume;
        s->dirty = true;
    }
    if (down) {
        s->last_input = now;
        if (s->hit == HIT_LEVEL || s->hit == HIT_LIGHT)
            slide(s, s->hit, x);
        else if (s->hit == HIT_PET || s->hit == HIT_LOOK) {
            s->look_x = x;
            s->look_y = y;
        } else if (s->hit != HIT_NONE && s->hit != pick(s, x, y)) {
            s->hit = HIT_NONE;
            s->dirty = true;
        }
        return PET_NONE;
    }
    hit_t hit = s->hit;
    s->hit = HIT_NONE;
    s->down = false;
    s->last_input = now;
    s->dirty = true;
    switch (hit) {
    case HIT_BACK:
        sheet(s, s->overlay == SHEET_NETWORK ? SHEET_SETTINGS : SHEET_NONE, now);
        break;
    case HIT_LEVEL:
        return PET_VOLUME;
    case HIT_LIGHT:
        return PET_BRIGHTNESS;
    case HIT_ENGLISH:
    case HIT_CHINESE: {
        const ui_language_t language = hit == HIT_CHINESE ? UI_CHINESE : UI_ENGLISH;
        if (language == s->language)
            break;
        s->language = language;
        return PET_LANGUAGE;
    }
    case HIT_NETWORK:
        sheet(s, SHEET_NETWORK, now);
        break;
    case HIT_VIDEO:
        sheet(s, SHEET_CONSENT, now);
        break;
    case HIT_OK: {
        bool camera = s->overlay == SHEET_CONSENT;
        sheet(s, SHEET_NONE, now);
        return camera ? PET_VISION : PET_WIFI;
    }
    case HIT_VOICE:
        return PET_VOICE;
    case HIT_STOP:
        return PET_STOP;
    case HIT_MUTE:
        s->muted = !s->muted;
        return PET_MUTE;
    case HIT_SOUND:
        sheet(s, s->overlay == SHEET_VOLUME ? SHEET_NONE : SHEET_VOLUME, now);
        break;
    case HIT_SETTINGS:
        sheet(s, SHEET_SETTINGS, now);
        break;
    case HIT_PET:
        s->pet_at = now;
        break;
    case HIT_LOOK:
        s->touch_at = now;
        break;
    case HIT_WIFI:
        return PET_WIFI;
    case HIT_DISMISS:
        return PET_DISMISS;
    default:
        break;
    }
    return PET_NONE;
}
pet_event_t pet_key(pet_ui_t *s, uint32_t now, bool down) {
    if (down && !s->held) {
        s->held = true;
        s->pressed_at = now;
        s->ignore_key = wake(s, now) || pet_busy(s);
        pet_cancel_touch(s);
        if (pet_busy(s))
            return PET_STOP;
    }
    if (down && !s->ignore_key && now - s->pressed_at >= 3000) {
        s->ignore_key = true;
        if (s->page == UI_READY)
            sheet(s, SHEET_NETWORK, now);
        else if (s->page == UI_WAIT || s->page == UI_PAIR || s->page == UI_WIFI || s->page == UI_ERROR)
            return PET_WIFI;
    }
    if (!down && s->held) {
        s->held = false;
        if (!s->ignore_key && now - s->pressed_at >= 40) {
            if (s->overlay != SHEET_NONE)
                sheet(s, SHEET_NONE, now);
            else if (s->page == UI_READY)
                return PET_VOICE;
            else if (s->page == UI_NOTICE || s->page == UI_BYE)
                return PET_DISMISS;
        }
    }
    return PET_NONE;
}
