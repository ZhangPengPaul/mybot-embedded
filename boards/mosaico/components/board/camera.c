// SPDX-License-Identifier: Apache-2.0
// H2 pin map and sensor start sequencing adapted from esp-mosaico-bsp,
// Copyright 2026 Espressif Systems (Shanghai) CO LTD.
#include "board.h"
#include "frame.h"
#include "display/desk_io.h"
#include <stdatomic.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/jpeg_encode.h"
#include "esp_jpeg_dec.h"
#include "esp_cam_ctlr.h"
#include "esp_cam_sensor_types.h"
#include "esp_video_device.h"
#include "esp_video_init.h"
#include "esp_video_ioctl.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "hal/usb_serial_jtag_ll.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "linux/videodev2.h"
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#define TAG "h2-camera"
enum {
    W = 640,
    H = 480,
    RAW = W * H * 2,
    MAX_JPEG = 128 * 1024,
    BUFS = 2,
    RESET = 53,
    PWDN = 48,
    FLASH = 34
};
static struct {
    int fd;
    bool powered, registered, streaming;
    i2c_master_bus_handle_t bus;
    uint8_t *buf[BUFS], *input, *out;
    size_t len[BUFS], cap;
    uint32_t stride;
    jpeg_encoder_handle_t encoder;
    int64_t next, next_preview;
    unsigned previews, max_preview_us;
    int warmup;
    unsigned encoded;
} cam = {.fd = -1};

static bool left_slot(void) {
    i2c_master_bus_config_t cfg = {.i2c_port = I2C_NUM_1,
                                   .sda_io_num = 0,
                                   .scl_io_num = 1,
                                   .clk_source = I2C_CLK_SRC_DEFAULT,
                                   .glitch_ignore_cnt = 7,
                                   .flags.enable_internal_pullup = true};
    if (i2c_new_master_bus(&cfg, &cam.bus) != ESP_OK)
        return false;
    // EEPROM address 0x50 on the left. Do not repurpose D4 or turn on a non-camera module.
    i2c_device_config_t dev = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x50, .scl_speed_hz = 100000};
    i2c_master_dev_handle_t eeprom;
    if (i2c_master_bus_add_device(cam.bus, &dev, &eeprom) != ESP_OK)
        return false;
    uint8_t zero = 0, info[4] = {0};
    esp_err_t ret = i2c_master_transmit_receive(eeprom, &zero, 1, info, sizeof info, 150);
    i2c_master_bus_rm_device(eeprom);
    return ret == ESP_OK && !memcmp(info, "ESP", 3) && info[3] == 0x07;
}
static bool output_pin(int pin, int level, gpio_mode_t mode) {
    if (gpio_set_level(pin, level) != ESP_OK)
        return false;
    gpio_config_t g = {.pin_bit_mask = 1ULL << pin, .mode = mode};
    return gpio_config(&g) == ESP_OK;
}
static bool start_dvp(void) {
    if (!left_slot()) {
        ESP_LOGW(TAG, "No official camera on left H2");
        return false;
    }
    // The D2 and flash lines share USB Serial/JTAG pads. Console output uses UART0.
    usb_serial_jtag_ll_phy_enable_pad(false);
    cam.powered = true;
    if (!output_pin(FLASH, 1, GPIO_MODE_OUTPUT_OD) || !output_pin(RESET, 0, GPIO_MODE_OUTPUT) ||
        !output_pin(PWDN, 1, GPIO_MODE_OUTPUT))
        return false;
    vTaskDelay(pdMS_TO_TICKS(12));
    gpio_set_level(PWDN, 0);
    vTaskDelay(pdMS_TO_TICKS(22));
    gpio_set_level(RESET, 1);
    vTaskDelay(pdMS_TO_TICKS(22));
    const esp_video_init_dvp_config_t dvp = {
        .sccb_config = {.init_sccb = false, .i2c_handle = cam.bus, .freq = 100000},
        .reset_pin = GPIO_NUM_NC,
        .pwdn_pin = GPIO_NUM_NC,
        .xclk_freq = 0,
        .dvp_pin = {.data_width = CAM_CTLR_DATA_WIDTH_8,
                    .data_io = {16, 15, 33, 4, 14, 12, 18, 13},
                    .vsync_io = 55,
                    .de_io = 19,
                    .pclk_io = 17,
                    .xclk_io = GPIO_NUM_NC}};
    const esp_video_init_config_t cfg = {.dvp = &dvp};
    if (esp_video_init_with_flags(&cfg, ESP_VIDEO_INIT_FLAGS_DVP) != ESP_OK)
        return false;
    cam.registered = true;
    cam.fd = open(ESP_VIDEO_DVP_DEVICE_NAME, O_RDWR);
    return cam.fd >= 0;
}
static bool sensor_io(uint32_t id, void *p, size_t bytes, bool write) {
    struct v4l2_ext_control c = {.id = id, .p_u8 = p, .size = bytes};
    struct v4l2_ext_controls ext = {
        .ctrl_class = V4L2_CTRL_CLASS_ESP_CAM_IOCTL, .count = 1, .controls = &c};
    return ioctl(cam.fd, write ? VIDIOC_S_EXT_CTRLS : VIDIOC_G_EXT_CTRLS, &ext) == 0;
}
#ifdef CONFIG_MOSAICO_ROTATE_CCW
#define ROTATE_CCW true
#else
#define ROTATE_CCW false
#endif

// IDF 6.1 enc_hb_tbl[YUV422][420] is zero even though the driver accepts
// that combination. Keep both settings at 4:2:2 (DMA2D block width 64).
// The IDF enum is named after YVYU, but S31 with pixel_reverse=false
// takes the original H2 UYVY bytes, as in the Mosaico wifi_http_cam BSP.
static const jpeg_encode_cfg_t fmt_jpeg = {
    .width = ROTATE_CCW ? H : W,
    .height = ROTATE_CCW ? W : H,
    .src_type = JPEG_ENCODE_IN_FORMAT_YUV422,
    .sub_sample = JPEG_DOWN_SAMPLING_YUV422,
    .image_quality = CONFIG_MOSAICO_JPEG_QUALITY,
    .pixel_reverse = false,
};

static uint32_t encode_frame(bool self_test) {
    uint32_t bytes = 0;
    int64_t start = esp_timer_get_time();
    esp_err_t rc =
        jpeg_encoder_process(cam.encoder, &fmt_jpeg, cam.input, RAW, cam.out, cam.cap, &bytes);
    unsigned usec = (unsigned)(esp_timer_get_time() - start);
    if (rc != ESP_OK || bytes < 4 || bytes > MAX_JPEG || cam.out[0] != 0xff || cam.out[1] != 0xd8 ||
        cam.out[bytes - 2] != 0xff || cam.out[bytes - 1] != 0xd9) {
        ESP_LOGE(TAG, "JPEG %s failed: %s, %u bytes, %u us", self_test ? "self-test" : "camera",
                 esp_err_to_name(rc), (unsigned)bytes, usec);
        return 0;
    }
    if (!self_test)
        cam.encoded++;
    if (self_test || cam.encoded == 1 || cam.encoded % 15 == 0)
        ESP_LOGI(TAG, "JPEG %s %ux%u 422, %u bytes, %u us, frames=%u",
                 self_test ? "self-test" : "camera", (unsigned)fmt_jpeg.width,
                 (unsigned)fmt_jpeg.height, (unsigned)bytes, usec, cam.encoded);
    return bytes;
}

// Test the same packing and hardware encoder as live video. Only the synthetic
// frame is decoded locally. The software decoder writes UYVY into the now idle
// DMA input buffer, so a test needs no additional full-frame allocation.
static bool jpeg_self_test(void) {
    static const uint8_t bars[][4] = {{90, 81, 240, 81}, {54, 145, 34, 145}, {240, 41, 110, 41}};
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t src[8], tile[8];
        memcpy(src, bars[i], 4);
        memcpy(src + 4, bars[i], 4);
        if (!frame_pack(src, sizeof src, 2, 2, 4, ROTATE_CCW, tile, sizeof tile))
            return false;
        for (unsigned j = 0; j < RAW / 3; j += sizeof tile)
            memcpy(cam.input + i * (RAW / 3) + j, tile, sizeof tile);
    }
    uint32_t bytes = encode_frame(true);
    if (!bytes)
        return false;
    jpeg_dec_config_t cfg = DEFAULT_JPEG_DEC_CONFIG();
    cfg.output_type = JPEG_PIXEL_FORMAT_CbYCrY;
    jpeg_dec_handle_t dec = NULL;
    jpeg_dec_io_t io = {.inbuf = cam.out, .inbuf_len = (int)bytes, .outbuf = cam.input};
    jpeg_dec_header_info_t header = {0};
    int required = 0;
    if (jpeg_dec_open(&cfg, &dec) != JPEG_ERR_OK) {
        ESP_LOGE(TAG, "JPEG color test decoder unavailable");
        return false;
    }
    bool ok = jpeg_dec_parse_header(dec, &io, &header) == JPEG_ERR_OK &&
              header.width == fmt_jpeg.width && header.height == fmt_jpeg.height &&
              jpeg_dec_get_outbuf_len(dec, &required) == JPEG_ERR_OK && required == RAW &&
              jpeg_dec_process(dec, &io) == JPEG_ERR_OK;
    jpeg_dec_close(dec);
    if (!ok) {
        ESP_LOGE(TAG, "JPEG color test decode failed: %ux%u bytes=%d", (unsigned)header.width,
                 (unsigned)header.height, required);
        return false;
    }
    int max_error = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const uint8_t *pair = cam.input + (i * 2 + 1) * (RAW / 6);
        for (unsigned k = 0; k < 4; ++k) {
            int delta = abs((int)pair[k] - bars[i][k]);
            if (delta > max_error)
                max_error = delta;
        }
        ESP_LOGI(TAG, "JPEG test bar %u UYVY=%u,%u,%u,%u", i, pair[0], pair[1], pair[2], pair[3]);
    }
    // DC quantization changes flat colours slightly. A component swap exceeds
    // this tolerance by a wide margin even at the lowest supported quality.
    if (max_error > 24) {
        ESP_LOGE(TAG, "JPEG color test mismatch: max_error=%d", max_error);
        return false;
    }
    ESP_LOGI(TAG, "JPEG color test passed: max_error=%d", max_error);
    return true;
}

static bool open_encoder(void) {
    jpeg_encode_engine_cfg_t engine = {.timeout_ms = 350};
    if (jpeg_new_encoder_engine(&engine, &cam.encoder) != ESP_OK)
        return false;
    jpeg_encode_memory_alloc_cfg_t mem = {.buffer_direction = JPEG_ENC_ALLOC_INPUT_BUFFER};
    size_t actual = 0;
    cam.input = jpeg_alloc_encoder_mem(RAW, &mem, &actual);
    if (!cam.input || actual < RAW)
        return false;
    mem.buffer_direction = JPEG_ENC_ALLOC_OUTPUT_BUFFER;
    cam.out = jpeg_alloc_encoder_mem(MAX_JPEG, &mem, &cam.cap);
    return cam.out && cam.cap >= MAX_JPEG && jpeg_self_test();
}
static bool setup_frames(void) {
    esp_cam_sensor_id_t chip = {0};
    if (!sensor_io(ESP_CAM_SENSOR_IOC_G_CHIP_ID, &chip, sizeof chip, false))
        return false;
    const bool sc = chip.pid == 0xda4a;
    if (!sc && chip.pid != 0x364c && chip.pid != 0x3641)
        return false;
    struct v4l2_format fmt = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
    if (ioctl(cam.fd, VIDIOC_G_FMT, &fmt) != 0)
        return false;
    const struct v4l2_pix_format *p = &fmt.fmt.pix;
    ESP_LOGI(TAG, "%s %ux%u", sc ? "SC101IOT" : "OV3640", (unsigned)p->width, (unsigned)p->height);
    cam.stride = p->bytesperline ? p->bytesperline : W * 2;
    if (p->width != W || p->height != H || p->pixelformat != V4L2_PIX_FMT_UYVY || cam.stride < W * 2)
        return false;
    if (sc) {
        // Same PCLK delay as the BSP's SC101IOT patch, without patching managed sources.
        esp_cam_sensor_reg_val_t delay = {.regaddr = 0x3640};
        if (!sensor_io(ESP_CAM_SENSOR_IOC_G_REG, &delay, sizeof delay, false))
            return false;
        delay.value &= ~3u;
        if (!sensor_io(ESP_CAM_SENSOR_IOC_S_REG, &delay, sizeof delay, true))
            return false;
    }
    struct timeval timeout = {.tv_sec = 1};
    if (ioctl(cam.fd, VIDIOC_S_DQBUF_TIMEOUT, &timeout) != 0)
        return false;
    struct v4l2_requestbuffers req = {
        .count = BUFS, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP};
    if (ioctl(cam.fd, VIDIOC_REQBUFS, &req) != 0 || req.count != BUFS)
        return false;
    for (unsigned i = 0; i < BUFS; i++) {
        struct v4l2_buffer b = {
            .index = i, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP};
        if (ioctl(cam.fd, VIDIOC_QUERYBUF, &b) != 0 || b.length < RAW)
            return false;
        cam.len[i] = b.length;
        cam.buf[i] = mmap(NULL, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, cam.fd, b.m.offset);
        if (cam.buf[i] == MAP_FAILED || !cam.buf[i] || ioctl(cam.fd, VIDIOC_QBUF, &b) != 0)
            return false;
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    cam.streaming = ioctl(cam.fd, VIDIOC_STREAMON, &type) == 0;
    cam.warmup = 3;
    return cam.streaming;
}
// Exactly one task owns DQBUF/QBUF. During the network handshake the local
// viewfinder starts immediately. The RTSA worker then takes ownership at a
// frame boundary. No driver buffer or JPEG is ever retained by the UI.
static atomic_bool handoff;
static bool priming;
static SemaphoreHandle_t primed;

static int read_frame(bool publish, const uint8_t **out, size_t *len) {
    *len = 0;
    struct v4l2_buffer b = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP};
    if (!cam.streaming || ioctl(cam.fd, VIDIOC_DQBUF, &b) != 0)
        return -1;
    int64_t now = esp_timer_get_time();
    bool usable = cam.warmup == 0 && !board_cancelled();
    bool fresh = publish && usable && now >= cam.next;
    if (cam.warmup > 0)
        cam.warmup--;
    bool valid = b.index < BUFS && b.bytesused <= cam.len[b.index] && !(b.flags & V4L2_BUF_FLAG_ERROR);
    if (usable && valid && now >= cam.next_preview) {
        cam.next_preview = now + 120000;
        desk_preview(cam.buf[b.index], b.bytesused, cam.stride, ROTATE_CCW);
        unsigned cost = (unsigned)(esp_timer_get_time() - now);
        if (cost > cam.max_preview_us)
            cam.max_preview_us = cost;
        ++cam.previews;
        if (cam.previews == 1 || cam.previews % 75 == 0)
            ESP_LOGI(TAG, "viewfinder frame=%u max_us=%u", cam.previews, cam.max_preview_us);
    }
    if (fresh && valid)
        valid = frame_pack(cam.buf[b.index], b.bytesused, W, H, cam.stride, ROTATE_CCW, cam.input, RAW);
    if (ioctl(cam.fd, VIDIOC_QBUF, &b) != 0 || !valid)
        return -1;
    if (!fresh)
        return 0;
    cam.next = now + 1000000;
    uint32_t bytes = encode_frame(false);
    if (!bytes)
        return -1;
    *out = cam.out;
    *len = bytes;
    return 0;
}
static void local_preview(void *arg) {
    (void)arg;
    while (!atomic_load(&handoff) && !board_cancelled()) {
        size_t n = 0;
        if (read_frame(false, NULL, &n) < 0)
            vTaskDelay(pdMS_TO_TICKS(24));
    }
    xSemaphoreGive(primed);
    vTaskDelete(NULL);
}
static void take_camera(void) {
    if (!priming)
        return;
    atomic_store(&handoff, true);
    xSemaphoreTake(primed, portMAX_DELAY);
    priming = false;
}
bool board_camera_open(void) {
    if (cam.fd >= 0 || board_cancelled() || !open_encoder() || board_cancelled() || !start_dvp() ||
        !setup_frames()) {
        board_camera_close();
        return false;
    }
    if (!primed)
        primed = xSemaphoreCreateBinary();
    atomic_store(&handoff, false);
    priming = primed && xTaskCreate(local_preview, "viewfinder", 5120, NULL, 4, NULL) == pdPASS;
    if (!priming)
        ESP_LOGW(TAG, "local preview deferred until RTC join");
    return true;
}
int board_camera_read(const uint8_t **out, size_t *len) {
    take_camera();
    return read_frame(true, out, len);
}
void board_camera_close(void) {
    take_camera();
    desk_preview_end();
    if (cam.previews)
        ESP_LOGI(TAG, "viewfinder closed frames=%u max_us=%u", cam.previews, cam.max_preview_us);

    if (cam.streaming) {
        int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (ioctl(cam.fd, VIDIOC_STREAMOFF, &type) != 0)
            ESP_LOGW(TAG, "STREAMOFF failed");
    }
    for (int i = 0; i < BUFS; i++)
        if (cam.buf[i] && cam.buf[i] != MAP_FAILED)
            munmap(cam.buf[i], cam.len[i]);
    if (cam.fd >= 0)
        close(cam.fd);
    if (cam.registered)
        esp_video_deinit_with_flags(ESP_VIDEO_INIT_FLAGS_DVP);
    if (cam.powered) {
        gpio_set_level(PWDN, 1);
        gpio_set_level(RESET, 0);
    }
    if (cam.bus)
        i2c_del_master_bus(cam.bus);
    if (cam.encoder)
        jpeg_del_encoder_engine(cam.encoder);
    free(cam.input);
    free(cam.out);
    memset(&cam, 0, sizeof cam);
    cam.fd = -1;
}
