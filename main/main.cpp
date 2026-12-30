// SPDX-License-Identifier: Apache-2.0
#include "board.h"
#include "rtc.h"
#include "studio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "ssid_manager.h"
#include "wifi_manager.h"
#include <atomic>
#include <cstring>
#include <ctime>

namespace {
constexpr const char *TAG = "mybot";
credentials_t auth{};
session_t session{};
nvs_handle_t store;
auto &wifi = WifiManager::GetInstance();
std::atomic_bool provisioned, disconnected;
int64_t now_ms() {
    return esp_timer_get_time() / 1000;
}
void pause_ms(int ms) {
    vTaskDelay(pdMS_TO_TICKS(ms));
}

bool persist(const char *key, const char *value) {
    esp_err_t r = *value ? nvs_set_str(store, key, value) : nvs_erase_key(store, key);
    if (!*value && r == ESP_ERR_NVS_NOT_FOUND)
        return true;
    return r == ESP_OK && nvs_commit(store) == ESP_OK;
}
template <size_t N> bool load(const char *key, char (&value)[N]) {
    size_t cap = N;
    esp_err_t r = nvs_get_str(store, key, value, &cap);
    if (r == ESP_ERR_NVS_NOT_FOUND) {
        value[0] = 0;
        return true;
    }
    return r == ESP_OK;
}
void clear_pair() {
    explicit_bzero(auth.pair_token, sizeof auth.pair_token);
    explicit_bzero(auth.code, sizeof auth.code);
}
void reset_auth() {
    clear_pair();
    explicit_bzero(auth.device_token, sizeof auth.device_token);
    persist("device", "");
}
void configure_wifi() {
    provisioned = false;
    clear_pair();
    wifi.StartConfigAp();
    std::string hint = wifi.GetApSsid() + "\n" + wifi.GetApWebUrl();
    board_show(SsidManager::GetInstance().GetSsidList().empty() ? UI_FIRST_WIFI : UI_WIFI,
               hint.c_str());
    while (wifi.IsConfigMode() && !provisioned.load()) {
        if (board_action(300) == ACT_WIFI && !SsidManager::GetInstance().GetSsidList().empty())
            break;
    }
    wifi.StopConfigAp();
    wifi.StartStation();
}
bool network() {
    if (!wifi.IsConnected()) {
        board_show(UI_WAIT, "正在连接 Wi-Fi");
        while (!wifi.IsConnected()) {
            if (board_action(300) == ACT_WIFI)
                configure_wifi();
        }
        wifi.SetPowerSaveLevel(WifiPowerSaveLevel::PERFORMANCE);
    }
    // A valid RTC clock is mandatory for TLS. Never disable certificate checks.
    if (time(nullptr) < 1735689600) {
        board_show(UI_WAIT, "正在同步时间");
        if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(6000)) != ESP_OK)
            return false;
    }
    return true;
}
bool wait_wifi(unsigned ms) {
    int64_t end = now_ms() + ms;
    while (now_ms() < end && wifi.IsConnected()) {
        if (board_action(200) == ACT_WIFI) {
            configure_wifi();
            return false;
        }
    }
    return wifi.IsConnected();
}
bool binding_ready() {
    if (!auth.device_token[0] && !auth.pair_token[0]) {
        board_show(UI_WAIT, "正在申请配对码");
        if (studio_pair(&auth) != CLIENT_OK) {
            clear_pair();
            board_show(UI_ERROR, "配对暂不可用，稍后重试");
            wait_wifi(6000);
            return false;
        }
    }
    const bool pairing = !auth.device_token[0];
    if (pairing) {
        board_show(UI_PAIR, auth.code);
        if (!wait_wifi(auth.poll_seconds * 1000u))
            return false;
    }
    client_status_t rc = studio_poll(&auth);
    if (rc == CLIENT_UNBOUND) {
        reset_auth();
        return false;
    }
    if (rc == CLIENT_PENDING || rc == CLIENT_CONFLICT) {
        if (!pairing)
            wait_wifi(3000);
        return false;
    }
    if (rc != CLIENT_OK) {
        board_show(UI_ERROR, "连接平台失败，稍后重试");
        wait_wifi(4000);
        return false;
    }
    if (pairing) {
        if (!persist("device", auth.device_token)) {
            explicit_bzero(auth.device_token, sizeof auth.device_token);
            board_show(UI_ERROR, "未能保存绑定，请重试");
            wait_wifi(3000);
            return false;
        }
        clear_pair();
    }
    return true;
}

void finish_cloud() {
    board_show(UI_STOPPING, "正在结束对话");
    uint32_t delay = 1000;
    while (session.id[0] && auth.device_token[0]) {
        if (!network())
            continue;
        client_status_t rc = studio_stop(&auth, session.id);
        if (rc == CLIENT_UNBOUND) {
            reset_auth();
            break;
        }
        if (rc == CLIENT_OK)
            break;
        board_show(UI_STOPPING, "正在重试，请稍候");
        wait_wifi(delay);
        delay = delay < 16000 ? delay * 2 : 30000;
    }
    while (!persist("pending", "")) {
        board_show(UI_ERROR, "无法清除本地通话状态");
        pause_ms(3000);
    }
    explicit_bzero(&session, sizeof session);
}

void in_call(bool camera) {
    int64_t last_ack = now_ms(), next = last_ack;
    board_show(camera ? UI_CAMERA : UI_VOICE, nullptr);
    while (rtc_running() && wifi.IsConnected() && !disconnected.load()) {
        if (board_action(80) == ACT_STOP)
            break;
        const int64_t now = now_ms();
        if (camera && should_end_video(now, rtc_last_video_ms(), last_ack))
            break;
        if (now < next)
            continue;
        if (!camera) {
            next = now + 30000;
            if (studio_poll(&auth) == CLIENT_UNBOUND)
                break;
            continue;
        }
        // First successful JPEG unlocks B. Subsequent heartbeats require fresh frames.
        if (!rtc_running())
            break;
        observation_t obs = OBS_INVALID;
        client_status_t rc = studio_heartbeat(&auth, session.id, true, &obs);
        next = now + HEALTH_INTERVAL_MS;
        if (rc == CLIENT_UNBOUND || rc == CLIENT_UNSUPPORTED || rc == CLIENT_BAD_RESPONSE ||
            obs == OBS_OFF)
            break;
        if (rc != CLIENT_OK) {
            board_show(UI_DEGRADED, "网络异常，正在重试");
            continue;
        }
        last_ack = now_ms();
        board_show(obs == OBS_WATCHING ? UI_OBSERVING
                   : obs == OBS_PAUSED ? UI_DEGRADED
                                       : UI_CAMERA,
                   nullptr);
    }
}

void conversation(bool camera) {
    board_show(camera ? UI_VIDEO_START : UI_CONNECTING, nullptr);
    disconnected = false;
    const char *message = nullptr;
    bool camera_open = false, audio_open = false, connected = false;
    do {
        if (board_cancelled())
            break;
        if (camera) {
            camera_open = board_camera_open();
            if (!camera_open) {
                message = "请检查左侧相机，或选择语音聊天";
                break;
            }
        }
        if (board_cancelled())
            break;
        audio_open = board_audio_open();
        if (!audio_open) {
            message = "音频设备启动失败";
            break;
        }
        if (board_cancelled())
            break;
        const client_status_t rc = studio_start(&auth, camera, &session);
        if (rc == CLIENT_UNBOUND) {
            reset_auth();
            break;
        }
        if (rc != CLIENT_OK) {
            message = (rc == CLIENT_UNSUPPORTED && camera) ? "请在应用中开启持续观察"
                      : rc == CLIENT_UNKNOWN               ? "暂时连不上，请稍后再试"
                                                           : "无法开始对话，请检查绑定";
            break;
        }
        if (!persist("pending", session.id)) {
            message = "无法保存通话状态";
            break;
        }
        if (!rtc_start(&session)) {
            message = board_cancelled() ? nullptr : "音视频连接失败";
            break;
        }
        connected = true;
        in_call(camera);
        if (!board_cancelled())
            message = wifi.IsConnected() ? "连接已中断，请重新开始" : "网络已断开，正在重新连接";
    } while (false);
    // Never depend on HTTPS to stop capture. The UI cancellation flag also stops media workers.
    board_show(UI_STOPPING, "正在结束对话");
    rtc_stop();
    if (camera_open)
        board_camera_close();
    if (audio_open)
        board_audio_close();
    if (session.id[0])
        finish_cloud();
    explicit_bzero(&session, sizeof session);
    if (message && !board_cancelled()) {
        board_show(UI_NOTICE, message);
    } else if (connected) {
        board_show(UI_BYE, nullptr);
    } else
        return;
    int64_t until = now_ms() + (message ? 6000 : 1700);
    while (now_ms() < until)
        if (board_action(70) == ACT_DISMISS)
            break;
}
} // namespace

extern "C" void app_main() {
    ESP_ERROR_CHECK(nvs_flash_init());
    if (!board_init()) {
        ESP_LOGE(TAG, "Board initialization failed");
        return;
    }
    if (!studio_configured()) {
        ESP_LOGE(TAG, "Set MYBOT_STUDIO_BASE_URL in menuconfig and rebuild");
        board_show(UI_ERROR, "请先设置平台 URL");
        return;
    }
    ESP_ERROR_CHECK(nvs_open(STUDIO_NVS, NVS_READWRITE, &store));
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));
    snprintf(auth.device, sizeof auth.device, "AG-%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2],
             mac[3], mac[4], mac[5]);
    if (!load("device", auth.device_token) || !load("pending", session.id) ||
        (session.id[0] && !valid_id(session.id))) {
        board_show(UI_ERROR, "本地设备数据异常");
        return;
    }
    WifiManagerConfig cfg;
    cfg.ap_ssid = std::string("MyBot-") + std::string(auth.device + 9);
    cfg.language = "zh-CN";
    wifi.SetEventCallback([](WifiEvent event, const std::string &) {
        if (event == WifiEvent::ConfigModeExitRequested)
            provisioned = true;
        if (event == WifiEvent::Disconnected)
            disconnected = true;
    });
    if (!wifi.Initialize(cfg)) {
        board_show(UI_ERROR, "网络初始化失败");
        return;
    }
    if (SsidManager::GetInstance().GetSsidList().empty())
        configure_wifi();
    else
        wifi.StartStation();
    const char *servers[] = {"ntp.aliyun.com", "time.cloudflare.com", "pool.ntp.org"};
    esp_sntp_config_t ntp = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(
        3, ESP_SNTP_SERVER_LIST(servers[0], servers[1], servers[2]));
    ESP_ERROR_CHECK(esp_netif_sntp_init(&ntp));
    bool ready = false;
    for (;;) {
        if (!wifi.IsConnected())
            ready = false;
        if (!network())
            continue;
        if (session.id[0])
            finish_cloud();
        if (!binding_ready()) {
            ready = false;
            continue;
        }
        if (!ready) {
            board_clear_cancel();
            board_show(UI_READY, nullptr);
            ready = true;
        }
        const int64_t until = now_ms() + auth.poll_seconds * 1000;
        while (wifi.IsConnected() && now_ms() < until) {
            action_t action = board_action(100);
            if (action == ACT_STOP) {
                // A fast cancel can replace the queued start while polling the service.
                board_clear_cancel();
                board_show(UI_READY, nullptr);
                continue;
            }
            if (action == ACT_WIFI) {
                ready = false;
                configure_wifi();
                break;
            }
            if (action == ACT_VOICE || action == ACT_VISION) {
                ready = false;
                conversation(action == ACT_VISION);
                break;
            }
        }
    }
}
