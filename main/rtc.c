// SPDX-License-Identifier: Apache-2.0
// RTSA string account and G722/JPEG configuration follows junlon2006/mybot-esp32.
// The selected board supplies a compatible RTSA binary, PCM and a complete JPEG.
#include "rtc.h"
#include "board.h"
#include "board_audio_config.h"
#include "agent_state.h"
#include "agora_rtc_api.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <string.h>

#define TAG "device-rtc"
enum {
    LOGGED = BIT0,
    SUBSCRIBED = BIT1,
    JOINED = BIT2,
    ABORT = BIT3,
    MIC_DONE = BIT4,
    CAM_DONE = BIT5,
    SPEAKER_DONE = BIT6,
    FIRST_VIDEO = BIT7
};
enum { PCM_FRAMES = 16000 * 60 / 1000 };
typedef struct {
    int16_t pcm[PCM_FRAMES];
} packet_t;
// Event and audio queue storage is reused across sessions, never freed from callbacks.
static EventGroupHandle_t events;
static QueueHandle_t audio;
static atomic_uint connection = CONNECTION_ID_INVALID;
static atomic_uint talker;
static atomic_bool live;
static char expected[65], subscribed_channel[65];
static bool initiated, logged, subscribed, joined, fault;
static unsigned workers;
static portMUX_TYPE video_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t last_video_ms;
static void mark_frame(int64_t t) {
    portENTER_CRITICAL(&video_lock);
    last_video_ms = t;
    portEXIT_CRITICAL(&video_lock);
}
int64_t rtc_last_video_ms(void) {
    portENTER_CRITICAL(&video_lock);
    int64_t t = last_video_ms;
    portEXIT_CRITICAL(&video_lock);
    return t;
}
bool rtc_running(void) {
    return atomic_load(&live) && !board_cancelled() && !(xEventGroupGetBits(events) & ABORT);
}
static bool current(connection_id_t c) {
    return atomic_load(&live) && c == atomic_load(&connection);
}
static void failed(connection_id_t c, int code, const char *ignored) {
    (void)ignored;
    if (current(c)) {
        ESP_LOGW(TAG, "RTC error %d", code);
        xEventGroupSetBits(events, ABORT);
    }
}
static void connection_lost(connection_id_t c) {
    if (current(c))
        xEventGroupSetBits(events, ABORT);
}
static void expiring(connection_id_t c, const char *token) {
    (void)token;
    connection_lost(c);
}
static void license_error(connection_id_t c, int code) {
    failed(c, code, NULL);
}
static void join_ok(connection_id_t c, uint32_t uid, int elapsed) {
    (void)uid;
    (void)elapsed;
    if (current(c))
        xEventGroupSetBits(events, JOINED);
}
static void user_in(connection_id_t c, const user_info_t *u, int elapsed) {
    (void)elapsed;
    if (current(c) && u && !strcmp(expected, u->user_account))
        atomic_store(&talker, u->uid);
}
static void user_out(connection_id_t c, const user_info_t *u, int reason) {
    (void)reason;
    if (current(c) && u && !strcmp(expected, u->user_account))
        connection_lost(c);
}
static void pcm_in(connection_id_t c, uint32_t uid, uint16_t ts, const void *p, size_t n,
                   const audio_frame_info_t *info) {
    (void)ts;
    if (!current(c) || !uid || uid != atomic_load(&talker) || !p || !info ||
        info->data_type != AUDIO_DATA_TYPE_PCM || n != sizeof(packet_t))
        return;
    (void)xQueueSend(audio, p, 0);
}
static void rtm_event(const char *uid, rtm_event_type_e e, rtm_err_code_e code) {
    (void)uid;
    if (atomic_load(&live))
        xEventGroupSetBits(events, (e == RTM_EVENT_TYPE_LOGIN && code == ERR_RTM_OK) ? LOGGED : ABORT);
}
static void agent_message(const char *channel, const char *sender, const void *msg, size_t length,
                          rtm_message_type_e type, const char *custom_type) {
    (void)type;
    (void)custom_type;
    if (!atomic_load(&live) || board_cancelled())
        return;
    agent_state_event_t event;
    if (agent_state_parse(channel, sender, subscribed_channel, expected, msg, length, &event) &&
        atomic_load(&live) && !board_cancelled()) {
        board_agent_state(&event);
    }
}
static void channel_event(const char *channel, rtm_err_code_e code) {
    (void)channel;
    if (atomic_load(&live))
        xEventGroupSetBits(events, code == ERR_RTM_OK ? SUBSCRIBED : ABORT);
}
static void finish(unsigned flag) {
    xEventGroupSetBits(events, flag);
    vTaskDelete(NULL);
}
static void microphone(void *arg) {
    (void)arg;
    // Each uplink frame carries MIC + synchronous DAC reference with cloud AEC.
    // The RTSA decoder still delivers mono packets to the speaker queue.
    int16_t pcm[PCM_FRAMES * MYBOT_CAPTURE_CHANNELS];
    audio_frame_info_t info = {.data_type = AUDIO_DATA_TYPE_PCM};
    int used = 0, errors = 0;
    unsigned accepted = 0, rejected = 0;
    while (rtc_running()) {
        int n = board_record(pcm + used * MYBOT_CAPTURE_CHANNELS, PCM_FRAMES - used);
        if (n < 0 || n > PCM_FRAMES - used) {
            xEventGroupSetBits(events, ABORT);
            break;
        }
        if (!n) {
            vTaskDelay(pdMS_TO_TICKS(3));
            continue;
        }
        used += n;
        if (used != PCM_FRAMES)
            continue;
        if (!rtc_running())
            break;
        // A mute gesture may land in the middle of the current 60 ms packet.
        if (board_mic_muted())
            memset(pcm, 0, sizeof pcm);
        int ret = agora_rtc_send_audio_data(atomic_load(&connection), pcm, sizeof pcm, &info);
        if (ret < 0)
            ++rejected;
        else if (++accepted == 1)
            ESP_LOGI(TAG, "audio uplink accepted, bytes=%u cloud_aec=%d ai_qos=%d",
                     (unsigned)sizeof pcm, MYBOT_CLOUD_AEC, MYBOT_AI_QOS);
        used = 0;
        errors = ret < 0 ? errors + 1 : 0;
        if (errors >= 30) {
            xEventGroupSetBits(events, ABORT);
            break;
        }
    }
    ESP_LOGI(TAG, "audio uplink accepted=%u rejected=%u", accepted, rejected);
    finish(MIC_DONE);
}
static void speaker(void *arg) {
    (void)arg;
    packet_t p;
    while (rtc_running()) {
        if (xQueueReceive(audio, &p, pdMS_TO_TICKS(80)) != pdTRUE)
            continue;
        for (int done = 0; done < PCM_FRAMES && rtc_running();) {
            int n = board_play(p.pcm + done, PCM_FRAMES - done);
            if (n < 0)
                xEventGroupSetBits(events, ABORT);
            if (n <= 0)
                break;
            done += n;
        }
    }
    finish(SPEAKER_DONE);
}
static void camera(void *arg) {
    (void)arg;
    video_frame_info_t info = {.data_type = VIDEO_DATA_TYPE_GENERIC_JPEG,
                               .stream_type = VIDEO_STREAM_HIGH,
                               .frame_type = VIDEO_FRAME_AUTO_DETECT,
                               .frame_rate = 1,
                               .rotation = VIDEO_ORIENTATION_0};
    int dropped = 0;
    unsigned accepted = 0, rejected = 0;
    int64_t first = esp_timer_get_time() / 1000;
    while (rtc_running()) {
        const uint8_t *jpeg = NULL;
        size_t n = 0;
        if (board_camera_read(&jpeg, &n) < 0) {
            if (++dropped >= 3) {
                xEventGroupSetBits(events, ABORT);
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(25));
            continue;
        }
        int64_t last = rtc_last_video_ms();
        if (esp_timer_get_time() / 1000 - (last ? last : first) >= VIDEO_STALE_MS) {
            xEventGroupSetBits(events, ABORT);
            break;
        }
        if (!n)
            continue;
        if (!rtc_running())
            break;
        int rc = agora_rtc_send_video_data(atomic_load(&connection), jpeg, n, &info);
        if (rc < 0) {
            ++rejected;
            ESP_LOGW(TAG, "JPEG send rejected: rc=%d", rc);
            continue;
        }
        ++accepted;
        if (accepted % 15 == 0)
            ESP_LOGI(TAG, "JPEG accepted=%u rejected=%u", accepted, rejected);
        mark_frame(esp_timer_get_time() / 1000);
        dropped = 0;
        if (!last) {
            ESP_LOGI(TAG, "first JPEG accepted (%u bytes)", (unsigned)n);
            xEventGroupSetBits(events, FIRST_VIDEO);
        }
    }
    ESP_LOGI(TAG, "JPEG total accepted=%u rejected=%u", accepted, rejected);
    finish(CAM_DONE);
}
static bool wait_for(unsigned flag, int64_t deadline) {
    while (rtc_running() && esp_timer_get_time() / 1000 < deadline) {
        EventBits_t bits =
            xEventGroupWaitBits(events, flag | ABORT, pdFALSE, pdFALSE, pdMS_TO_TICKS(80));
        if ((bits & flag) && !(bits & ABORT))
            return true;
    }
    return false;
}
static bool worker(TaskFunction_t run, const char *name, unsigned flag, int priority) {
    const unsigned extra = flag == MIC_DONE ? (MYBOT_CAPTURE_CHANNELS - 1) * sizeof(packet_t) : 0;
    if (xTaskCreate(run, name, 8192 + extra, NULL, priority, NULL) != pdPASS)
        return false;
    workers |= flag;
    return true;
}
bool rtc_start(const session_t *s) {
    if (fault || initiated || board_cancelled())
        return false;
    if (!events)
        events = xEventGroupCreate();
    if (!audio)
        audio = xQueueCreate(6, sizeof(packet_t));
    if (!events || !audio)
        return false;
    xQueueReset(audio);
    xEventGroupClearBits(events, 0xff);
    mark_frame(0);
    atomic_store(&talker, 0);
    strcpy(expected, s->agent);
    strcpy(subscribed_channel, s->channel);
    const int64_t deadline = esp_timer_get_time() / 1000 + 10500;
    static agora_rtc_event_handler_t cb = {.on_join_channel_success = join_ok,
                                           .on_connection_lost = connection_lost,
                                           .on_reconnecting = connection_lost,
                                           .on_user_joined_with_user_account = user_in,
                                           .on_user_offline_with_user_account = user_out,
                                           .on_audio_data = pcm_in,
                                           .on_error = failed,
                                           .on_token_privilege_will_expire = expiring,
                                           .on_license_validation_failure = license_error};
    rtc_service_option_t options = {
        .area_code = AREA_CODE_CN, .log_cfg.log_level = RTC_LOG_ERROR, .use_string_uid = true};
    if (agora_rtc_init(s->app, &cb, &options) < 0)
        return false;
    initiated = true;
    atomic_store(&live, true);
    static const agora_rtm_handler_t rtm = {.on_rtm_event = rtm_event,
                                            .on_rtm_subscribe_result = channel_event,
                                            .on_rtm_subscribe_data = agent_message};
    logged = agora_rtm_login(s->uid, s->token, &rtm) >= 0;
    if (!logged || !wait_for(LOGGED, deadline))
        goto fail;
    subscribed = agora_rtm_subscribe(s->channel) >= 0;
    if (!subscribed || !wait_for(SUBSCRIBED, deadline))
        goto fail;
    connection_id_t id = CONNECTION_ID_INVALID;
    if (agora_rtc_create_connection(&id) < 0)
        goto fail;
    atomic_store(&connection, id);
    rtc_channel_options_t ch = {.auto_subscribe_audio = true,
                                .auto_subscribe_video = false,
                                .enable_audio_jitter_buffer = true,
                                .enable_audio_decode = true,
                                .enable_audio_ai_qos = MYBOT_AI_QOS,
                                .enable_audio_downlink_aec = MYBOT_CLOUD_AEC,
                                // RTSA pairs MIC/reference on send, playback remains mono.
                                .audio_codec_opt = {.audio_codec_type = AUDIO_CODEC_TYPE_G722,
                                                    .pcm_sample_rate = 16000,
                                                    .pcm_channel_num = 1,
                                                    .pcm_duration = 60}};
    if (s->vision)
        agora_rtc_set_bwe_param(id, 64000, 1500000, 600000);
    joined = agora_rtc_join_channel_with_user_account(id, s->channel, s->uid, s->token, &ch) >= 0;
    if (!joined || !wait_for(JOINED, deadline))
        goto fail;
    if (!worker(speaker, "spk", SPEAKER_DONE, 7) || !worker(microphone, "mic", MIC_DONE, 8))
        goto fail;
    if (s->vision && (!worker(camera, "cam", CAM_DONE, 5) || !wait_for(FIRST_VIDEO, deadline)))
        goto fail;
    ESP_LOGI(TAG, "RTSA joined, camera=%d", s->vision);
    return rtc_running();
fail:
    ESP_LOGW(TAG, "RTSA start failed, flags=%x", (unsigned)xEventGroupGetBits(events));
    rtc_stop();
    return false;
}
void rtc_stop(void) {
    atomic_store(&live, false);
    if (workers) {
        xEventGroupWaitBits(events, workers, pdFALSE, pdTRUE, portMAX_DELAY);
        workers = 0;
    }
    connection_id_t c = atomic_exchange(&connection, CONNECTION_ID_INVALID);
    if (joined)
        agora_rtc_leave_channel(c);
    if (c != CONNECTION_ID_INVALID)
        agora_rtc_destroy_connection(c);
    if (subscribed)
        agora_rtm_unsubscribe(subscribed_channel);
    if (logged)
        agora_rtm_logout();
    if (initiated && agora_rtc_fini() < 0)
        fault = true;
    initiated = joined = logged = subscribed = false;
}
