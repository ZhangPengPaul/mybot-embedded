// SPDX-License-Identifier: Apache-2.0
#include "board.h"
#include "board_config.h"
#include "mosaico_hardware.h"
#include "audio/mosaico_codec_audio.h"
#include "esp_psram.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_console.h"
#include "tinyusb_cdc_acm.h"
#include "esp_log.h"

#include "display/desk_io.h"
#include <string.h>

bool screen_init(void);
static void *mic, *speaker, *volume;
static const mybot_audio_capture_ops_t *input;
static const mybot_audio_playback_ops_t *output;
static const mybot_audio_volume_ops_t *gain;

int desk_volume(void) {
    int v = MYBOT_AUDIO_DEFAULT_VOLUME;
    if (volume)
        gain->get_volume(volume, &v);
    return v;
}
bool desk_volume_set(int v) {
    return volume && gain->set_volume(volume, v) == 0;
}

const char *board_model(void) {
    return MYBOT_BOARD_NAME;
}
bool board_init(void) {
    if (!esp_psram_is_initialized() || mosaico_hardware_init() != 0)
        return false;
    // Native HS USB is separate from GPIO33/34, reused by the camera.
    tinyusb_config_t usb = TINYUSB_DEFAULT_CONFIG();
    usb.task.xCoreID = 0;
    const tinyusb_config_cdcacm_t cdc = {.cdc_port = TINYUSB_CDC_ACM_0};
    if (tinyusb_driver_install(&usb) != ESP_OK || tinyusb_cdcacm_init(&cdc) != ESP_OK ||
        tinyusb_console_init(TINYUSB_CDC_ACM_0) != ESP_OK)
        ESP_LOGW("mosaico", "CDC unavailable, retaining UART0 console");
    ESP_LOGI("mosaico", "MyBot device %s", board_model());
    gain = mybot_mosaico_audio_volume_ops();
    return gain->init(&volume) == 0 && screen_init();
}

bool board_audio_open(void) {
    input = mybot_mosaico_audio_capture_ops();
    output = mybot_mosaico_audio_playback_ops();
    if (!volume || output->init(&speaker, 16000, 1, 16) ||
        input->init(&mic, 16000, MYBOT_CAPTURE_CHANNELS, 16) ||
        output->start(speaker) || input->start(mic)) {
        board_audio_close();
        return false;
    }
    return true;
}

int board_record(int16_t *buf, int frames) {
    int n = input->read(mic, buf, frames);
    if (n > 0 && n <= frames) {
        if (board_mic_muted())
            memset(buf, 0, n * MYBOT_CAPTURE_CHANNELS * sizeof *buf);
        else
            desk_meter(false, buf, n, MYBOT_CAPTURE_CHANNELS);
    }
    return n;
}
int board_play(const int16_t *buf, int frames) {
    int n = output->write(speaker, buf, frames);
    if (n > 0 && n <= frames)
        desk_meter(true, buf, n, 1);
    return n;
}

void board_audio_close(void) {
    if (mic) {
        input->stop(mic);
        input->destroy(mic);
        mic = NULL;
    }
    if (speaker) {
        output->stop(speaker);
        output->destroy(speaker);
        speaker = NULL;
    }
    // The settings sheet owns one volume context for the device lifetime.
}
