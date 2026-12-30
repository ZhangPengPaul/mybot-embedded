// SPDX-License-Identifier: Apache-2.0
// LVGL RGB565 SPI flush follows the Mosaico reference's staging-buffer ownership.
#include "board.h"
#include "board_config.h"
#include "display/mosaico_panel.h"
#include "display/panel_grid.h"
#include "display/mosaico_touch.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "display/companion.h"
#include "display/desk_io.h"
#include "esp_lcd_co5300.h"
#include "frame.h"
#include "nvs.h"
#include <time.h>
#include <stdatomic.h>
#include <string.h>

static mybot_mosaico_panel_t panel;
static mybot_mosaico_touch_t touch;
static SemaphoreHandle_t sent;
static QueueHandle_t views, actions, signals;
static atomic_bool cancelled, display_failed;
typedef struct {
    screen_state_t state;
    char text[128];
} view_t;
static bool IRAM_ATTR transmitted(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *event,
                                  void *arg) {
    (void)io;
    (void)event;
    (void)arg;
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(sent, &wake);
    return wake == pdTRUE;
}
static void align_pixels(lv_event_t *e) {
    lv_area_t *a = lv_event_get_param(e);
    mosaico_align_bounds(&a->x1, &a->y1, &a->x2, &a->y2);
}
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *pixels) {
    size_t n = lv_area_get_size(a);
    static bool reported = false;
    const int w = lv_area_get_width(a), h = lv_area_get_height(a);
    if ((a->x1 | a->y1 | w | h) & 3) {
        ESP_LOGE("screen", "unexpected panel bounds %d,%d %dx%d", (int)a->x1, (int)a->y1, w, h);
        atomic_store(&display_failed, true);
        atomic_store(&cancelled, true);
    }
    if (!reported && w == 320) {
        reported = true;
        ESP_LOGI("screen", "viewfinder LCD first tile y=%d size=%dx%d", (int)a->y1, w, h);
    }
    if (n * 2 > panel.transfer_bytes) {
        atomic_store(&display_failed, true);
        atomic_store(&cancelled, true);
    }
    if (!atomic_load(&display_failed)) {
        memcpy(panel.dma_buffer, pixels, n * 2);
        lv_draw_sw_rgb565_swap(panel.dma_buffer, n);
        if (esp_lcd_panel_draw_bitmap(panel.handle, a->x1, a->y1, a->x2 + 1, a->y2 + 1,
                                      panel.dma_buffer) != ESP_OK ||
            !xSemaphoreTake(sent, pdMS_TO_TICKS(500))) {
            // DMA may still own staging memory. No further writes or camera sessions.
            atomic_store(&display_failed, true);
            atomic_store(&cancelled, true);
            ESP_LOGE("screen", "display DMA failed");
        }
    }
    lv_display_flush_ready(d);
}
static uint32_t tick(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

// These surfaces are never passed to the encoder. The producer can replace
// an unpresented frame, but never waits for LVGL or touches the front buffer.
static SemaphoreHandle_t frame_lock;
static uint16_t *front, *back, *layer;
static uint32_t published_at;
static bool pending, purge;
static atomic_bool muted;
static atomic_uint meters[2];
static pet_ui_t state;
static lv_obj_t *canvas;
static lv_image_dsc_t scene;
static nvs_handle_t preferences;
// Only the display task touches pet_ui_t. Pairing and Wi-Fi tasks read this snapshot.
static atomic_int active_language;
ui_language_t board_language(void) {
    return (ui_language_t)atomic_load(&active_language);
}
static int applied_light = -1;
static uint32_t paint_at, clock_at, next_second;
static bool full = true;

void desk_preview(const uint8_t *src, size_t bytes, unsigned stride, bool rotate) {
    if (board_cancelled() || !xSemaphoreTake(frame_lock, 0))
        return;
    if (frame_preview(src, bytes, stride, rotate, back, PREVIEW_PIXELS)) {
        published_at = tick();
        pending = true;
        purge = false;
    }
    xSemaphoreGive(frame_lock);
}
void desk_preview_end(void) {
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    pending = false;
    purge = true;
    xSemaphoreGive(frame_lock);
}
static bool acquire_frame(void) {
    if (!xSemaphoreTake(frame_lock, 0))
        return false;
    bool changed = false;
    if (purge) {
        memset(front, 0, PREVIEW_PIXELS * 2);
        memset(back, 0, PREVIEW_PIXELS * 2);
        purge = false;
        state.has_frame = false;
        state.dirty = true;
    }
    if (pending) {
        if (pet_video(&state) && !board_cancelled()) {
            uint16_t *swap = front;
            front = back;
            back = swap;
            if (!state.has_frame)
                state.dirty = true;
            state.last_frame = published_at;
            state.has_frame = true;
            changed = true;
        }
        pending = false;
    }
    xSemaphoreGive(frame_lock);
    return changed;
}
void board_agent_state(const agent_state_event_t *event) {
    if (signals && event)
        xQueueSend(signals, event, 0);
}
bool board_mic_muted(void) {
    return atomic_load(&muted);
}
void desk_meter(bool speaker, const int16_t *pcm, int count, int channels) {
    if (count <= 0)
        return;
    unsigned sum = 0;
    for (int i = 0; i < count; i += 4) {
        int a = pcm[i * channels]; // Skip the DAC reference when measuring the microphone.
        sum += (unsigned)(a < 0 ? -a : a);
    }
    unsigned mean = sum / ((count + 3) / 4);
    int amp = mean < 70 ? 0 : (mean - 70) / 13;
    if (amp > 100)
        amp = 100;
    if (amp)
        atomic_store(&meters[speaker ? 1 : 0], ((tick() & 0xffffff) << 8) | (unsigned)amp);
}
static int read_meter(int i, uint32_t now) {
    unsigned word = atomic_load(&meters[i]);
    return (((now - (word >> 8)) & 0xffffff) < 100) ? (int)(word & 255) : 0;
}

static void push(action_t action) {
    if (action == ACT_STOP)
        atomic_store(&cancelled, true);
    xQueueOverwrite(actions, &action);
}
static void perform(pet_event_t ev, uint32_t now) {
    switch (ev) {
    case PET_VISION:
    case PET_VOICE:
        push(ev == PET_VISION ? ACT_VISION : ACT_VOICE);
        pet_show(&state, ev == PET_VISION ? UI_VIDEO_START : UI_CONNECTING, "", now);
        break;
    case PET_STOP:
        push(ACT_STOP);
        pet_show(&state, UI_STOPPING, ui_text(state.language, TXT_ENDING), now);
        break;
    case PET_WIFI:
        push(ACT_WIFI);
        break;
    case PET_MUTE:
        atomic_store(&muted, state.muted);
        break;
    case PET_DISMISS:
        push(ACT_DISMISS);
        break;
    case PET_VOLUME:
        if (!desk_volume_set(state.volume))
            state.volume = desk_volume();
        break;
    case PET_LANGUAGE:
        atomic_store(&active_language, state.language);
        if (preferences && nvs_set_u8(preferences, "language", (uint8_t)state.language) == ESP_OK &&
            nvs_commit(preferences) == ESP_OK)
            ESP_LOGI("screen", "Saved language=%s", state.language == UI_CHINESE ? "zh-CN" : "en-US");
        else
            ESP_LOGW("screen", "Language changed for this boot only");
        break;
    case PET_BRIGHTNESS:
        if (preferences && nvs_set_u8(preferences, "light", (uint8_t)state.light) == ESP_OK)
            nvs_commit(preferences);
        break;
    default:
        break;
    }
    if (ev != PET_NONE)
        full = true;
}
static void apply_light(void) {
    int target = state.asleep ? 10 : state.light;
    if (target == applied_light)
        return;
    if (esp_lcd_panel_co5300_set_brightness(panel.handle, (uint8_t)target) != ESP_OK) {
        ESP_LOGW("screen", "brightness change unavailable");
    }
    applied_light = target;
}
static void invalidate(int x, int y, int w, int h) {
    lv_area_t area = {.x1 = x, .y1 = y, .x2 = x + w - 1, .y2 = y + h - 1};
    lv_obj_invalidate_area(canvas, &area);
}
static void paint(uint32_t now, bool frame) {
    if (atomic_load(&display_failed))
        return;
    const bool changed = full || state.dirty;
    uint32_t interval = state.asleep ? 250 : pet_busy(&state) ? 60 : 82;
    if (!changed && !frame && now - paint_at < interval)
        return;
    if (!changed && !frame &&
        (state.page == UI_WIFI || state.page == UI_FIRST_WIFI || state.overlay == SHEET_SETTINGS))
        return;
    paint_at = now;
    pet_audio(&state, now, read_meter(0, now), read_meter(1, now));
    static const char *shown_caption;
    const char *caption = pet_live(&state) ? pet_caption(&state) : NULL;
    if (caption != shown_caption) {
        if (caption)
            ESP_LOGI("screen", "companion caption=%s", caption);
        shown_caption = caption;
    }
    apply_light();
    pet_render(&state, now, state.has_frame ? front : NULL, layer);
    bool clock_due = pet_busy(&state) && now - next_second >= 1000;
    if (clock_due)
        next_second = now;
    if (changed || state.landscape || state.overlay != SHEET_NONE || state.asleep ||
        (pet_video(&state) && now - state.video_at < 520)) {
        invalidate(0, 0, 480, 480);
    } else if (pet_video(&state)) {
        invalidate(292, 28, 188, 224);
        if (frame || (state.touch_at && now - state.touch_at < 1530))
            // 320 x 60 RGB565 pixels use one 38,400-byte DMA transfer exactly.
            invalidate(8, 52, 320, 412);
        if (clock_due)
            invalidate(0, 0, 312, 52);
    } else if (pet_busy(&state)) {
        invalidate(76, 30, 328, 310);
        if (clock_due)
            invalidate(0, 0, 168, 68);
    } else {
        invalidate(72, 37, 336, 305);
    }
    state.dirty = false;
    full = false;
    lv_refr_now(lv_display_get_default());
}

static void ui_loop(void *arg) {
    (void)arg;
    bool stable = false, last = false;
    uint32_t edge = 0;
    for (;;) {
        uint32_t now = tick();
        view_t v;
        if (xQueueReceive(views, &v, 0) == pdTRUE) {
            // A delayed heartbeat cannot restore camera UI after the local stop.
            if (!(atomic_load(&cancelled) &&
                  (v.state == UI_CAMERA || v.state == UI_OBSERVING || v.state == UI_DEGRADED ||
                   v.state == UI_VOICE || v.state == UI_VIDEO_START || v.state == UI_CONNECTING))) {
                pet_show(&state, v.state, v.text, now);
                if (!pet_busy(&state)) {
                    atomic_store(&muted, false);
                    atomic_store(&meters[0], 0);
                    atomic_store(&meters[1], 0);
                }
            }
        }
        agent_state_event_t signal;
        while (xQueueReceive(signals, &signal, 0) == pdTRUE) {
            if (!board_cancelled() && pet_busy(&state)) {
                pet_signal(&state, signal, now);
                ESP_LOGI("screen", "companion rtm A %s=%u",
                         signal.kind == AGENT_SPEAKING   ? "speaking"
                         : signal.kind == AGENT_THINKING ? "thinking"
                                                         : "listening",
                         (unsigned)signal.active);
            }
        }
        bool down = false;
        uint16_t x = 0, y = 0;
        if (mybot_mosaico_touch_read(&touch, &x, &y, &down) == 0)
            perform(pet_touch(&state, now, down, x, y), now);
        else if (state.down && state.hit != HIT_NONE)
            pet_cancel_touch(&state);
        bool raw = gpio_get_level(MYBOT_AI_BUTTON_GPIO) == 0;
        if (raw != last) {
            last = raw;
            edge = now;
        }
        if (now - edge >= 28)
            stable = raw;
        perform(pet_key(&state, now, stable), now);
        if (state.page == UI_READY && (state.hour < 0 || now - clock_at > 2000)) {
            clock_at = now;
            time_t sec = time(NULL);
            if (sec >= 1735689600) {
                struct tm clock;
                // The display uses China Standard Time, independent of UTC logs.
                sec += 8 * 3600;
                gmtime_r(&sec, &clock);
                if (state.minute != clock.tm_min || state.hour != clock.tm_hour)
                    full = true;
                state.hour = clock.tm_hour;
                state.minute = clock.tm_min;
            }
        }
        bool frame = acquire_frame();
        pet_tick(&state, now);
        paint(now, frame);
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(12));
    }
}
bool screen_init(void) {
    gpio_config_t key = {
        .pin_bit_mask = 1ULL << MYBOT_AI_BUTTON_GPIO, .mode = GPIO_MODE_INPUT, .pull_up_en = true};
    sent = xSemaphoreCreateBinary();
    views = xQueueCreate(1, sizeof(view_t));
    actions = xQueueCreate(1, sizeof(action_t));
    signals = xQueueCreate(12, sizeof(agent_state_event_t));
    if (!sent || !views || !actions || !signals || gpio_config(&key) != ESP_OK ||
        mybot_mosaico_panel_open(&panel) || mybot_mosaico_touch_open(&touch))
        return false;
    const esp_lcd_panel_io_callbacks_t cb = {.on_color_trans_done = transmitted};
    if (esp_lcd_panel_io_register_event_callbacks(panel.io, &cb, NULL) != ESP_OK)
        return false;
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *d = lv_display_create(480, 480);
    void *draw = heap_caps_malloc(panel.transfer_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!d || !draw)
        return false;
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, draw, NULL, panel.transfer_bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_add_event_cb(d, align_pixels, LV_EVENT_INVALIDATE_AREA, NULL);
    lv_display_set_flush_cb(d, flush);
    frame_lock = xSemaphoreCreateMutex();
    front = heap_caps_calloc(PREVIEW_PIXELS, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    back = heap_caps_calloc(PREVIEW_PIXELS, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    layer = heap_caps_malloc(480 * 480 * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!frame_lock || !front || !back || !layer)
        return false;
    uint8_t light = 82, language = UI_ENGLISH;
    if (nvs_open("screen", NVS_READWRITE, &preferences) == ESP_OK) {
        nvs_get_u8(preferences, "light", &light);
        if (nvs_get_u8(preferences, "language", &language) != ESP_OK)
            language = UI_ENGLISH;
    }
    pet_init(&state, tick(), desk_volume(), light >= 10 && light <= 100 ? light : 82);
    state.language = ui_language_from_pref(language);
    atomic_store(&active_language, state.language);
#ifndef CONFIG_MOSAICO_ROTATE_CCW
    state.landscape = true;
#endif
    extern const uint8_t art[] asm("_binary_companion_bin_start");
    extern const uint8_t end[] asm("_binary_companion_bin_end");
    uint32_t meta[2];
    memcpy(meta, art + 32, sizeof meta);
    if (meta[0] != 0x314b5053 || meta[1] != (size_t)(end - art)) {
        ESP_LOGE("screen", "invalid companion assets");
        return false;
    }
    pet_load_art(art);
    pet_render(&state, tick(), NULL, layer);
    scene.header.magic = LV_IMAGE_HEADER_MAGIC;
    scene.header.cf = LV_COLOR_FORMAT_RGB565;
    scene.header.w = 480;
    scene.header.h = 480;
    scene.header.stride = 960;
    scene.data_size = 480 * 480 * 2;
    scene.data = (const uint8_t *)layer;
    canvas = lv_image_create(lv_screen_active());
    if (!canvas)
        return false;
    lv_image_set_src(canvas, &scene);
    lv_obj_set_pos(canvas, 0, 0);
    lv_obj_set_size(canvas, 480, 480);
    lv_obj_set_style_bg_opa(lv_screen_active(), LV_OPA_TRANSP, 0);
    ESP_LOGI("screen", "companion ready, 480x480, preview surfaces 2 x %d, language=%s",
             PREVIEW_PIXELS * 2, state.language == UI_CHINESE ? "zh-CN" : "en-US");
    return xTaskCreate(ui_loop, "display", 12288, NULL, 4, NULL) == pdPASS;
}
void board_show(screen_state_t state, const char *text) {
    view_t v = {.state = state};
    if (text)
        strlcpy(v.text, text, sizeof v.text);
    xQueueOverwrite(views, &v);
}
action_t board_action(unsigned wait_ms) {
    action_t a = ACT_NONE;
    xQueueReceive(actions, &a, pdMS_TO_TICKS(wait_ms));
    return a;
}
bool board_cancelled(void) {
    return atomic_load(&cancelled) || atomic_load(&display_failed);
}
void board_clear_cancel(void) {
    xQueueReset(actions);
    xQueueReset(signals);
    atomic_store(&cancelled, false);
}
