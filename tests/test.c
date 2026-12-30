#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "protocol.h"
#include "frame.h"
// Non-square UYVY colour bars with padding, as on H2. After CCW rotation
// the rightmost source pair must become the top two rows of the UYVY frame.
static void colour_bars(void) {
    const uint8_t src[] = {90, 81, 240, 82, 240, 41, 110, 42, 0xff, 0xff,
                           90, 83, 240, 84, 240, 43, 110, 44, 0xff, 0xff};
    const uint8_t rotated[] = {240, 42, 110, 44, 240, 41, 110, 43, 90, 82, 240, 84, 90, 81, 240, 83};
    uint8_t dst[sizeof rotated + 1] = {0};
    assert(frame_pack(src, sizeof src, 4, 2, 10, true, dst, sizeof rotated));
    assert(!memcmp(dst, rotated, sizeof rotated) && !dst[sizeof rotated]);
}
// With the wrong byte order a uniform colour becomes alternating bright/dark columns.
// Exercise every 16-pixel tile and all three bands at the actual sensor resolution.
static void vga_bars(void) {
    enum { W = 640, H = 480, STRIDE = W * 2 + 16 };
    static uint8_t raw[STRIDE * H], out[W * H * 2];
    static const uint8_t bars[][4] = {{90, 81, 240, 81}, {54, 145, 34, 145}, {240, 41, 110, 41}};
    for (unsigned y = 0; y < H; ++y)
        for (unsigned x = 0; x < W; x += 2)
            memcpy(&raw[STRIDE * y + x * 2], bars[y / 160], 4);
    for (int rotate = 0; rotate <= 1; ++rotate) {
        assert(frame_pack(raw, sizeof raw, W, H, STRIDE, rotate, out, sizeof out));
        for (unsigned y = 0; y < H; ++y) {
            for (unsigned x = 0; x < W; ++x) {
                unsigned pos = rotate ? (W - 1 - x) * H + y : y * W + x;
                const uint8_t *pair = out + (pos & ~1u) * 2;
                assert(memcmp(pair, bars[y / 160], 4) == 0);
            }
        }
    }
}
static void frames(void) {
    uint8_t src[] = {30, 1, 80, 2, 0, 0, 50, 3, 100, 4, 0, 0};
    uint8_t dst[8];
    assert(frame_pack(src, 12, 2, 2, 6, true, dst, 8));
    assert(!memcmp(dst, (uint8_t[]){40, 2, 90, 4, 40, 1, 90, 3}, 8));
    assert(frame_pack(src, 12, 2, 2, 6, false, dst, 8));
    assert(!memcmp(dst, (uint8_t[]){30, 1, 80, 2, 50, 3, 100, 4}, 8));
    assert(!frame_pack(src, 11, 2, 2, 6, true, dst, 8));
    assert(!frame_pack(src, 12, 2, 2, 6, true, dst, 7));
    assert(!frame_pack(src, 12, 1, 2, 6, true, dst, 8));
    assert(!frame_pack(src, 12, 2, 2, 3, true, dst, 8));
}
static void check_agent_audio(const cJSON *p) {
    const cJSON *audio = cJSON_GetObjectItem(p, "audio");
    const cJSON *features = cJSON_GetObjectItem(p, "features");
    assert(cJSON_IsTrue(cJSON_GetObjectItem(features, "cloud_aec")));
    assert(cJSON_IsTrue(cJSON_GetObjectItem(features, "ai_qos")));
    assert(cJSON_IsFalse(cJSON_GetObjectItem(features, "show_transcript")));
    assert(equals(audio, "codec", "G722"));
    assert(cJSON_GetObjectItem(audio, "sample_rate")->valueint == 16000);
    assert(cJSON_GetObjectItem(audio, "channels")->valueint == 2);
    assert(cJSON_GetObjectItem(audio, "bit_depth")->valueint == 16);
    assert(cJSON_GetObjectItem(audio, "p_time")->valueint == 60);
}

int main(void) {
    frames();
    colour_bars();
    vga_bars();
    char buf[384]; // Same capacity as studio_start.
    const char *uuid = "9cfdc0cf-fcd7-48bf-bdc4-68c7c4da567e";
    assert(start_payload(buf, sizeof buf, uuid));
    cJSON *p = cJSON_Parse(buf);
    assert(equals(p, "start_request_id", uuid));
    assert(cJSON_IsTrue(cJSON_GetObjectItem(p, "vision_consent")));
    assert(cJSON_GetObjectItem(p, "vision_version")->valueint == 1);
    check_agent_audio(p);
    cJSON_Delete(p);
    assert(start_payload(buf, sizeof buf, NULL));
    p = cJSON_Parse(buf);
    check_agent_audio(p);
    assert(cJSON_IsTrue(cJSON_GetObjectItem(p, "camera_disabled")));
    assert(!cJSON_HasObjectItem(p, "vision_consent"));
    cJSON_Delete(p);
    assert(!start_payload(buf, 32, uuid));
    p = cJSON_Parse("{\"mode\":\"device\",\"device_id\":\"dev\",\"conversation_id\":\"conv_0\","
                    "\"status\":\"started\",\"agent_uid\":\"agent\",\"data_channel\":\"rtm\",\"rtc\":{"
                    "\"uid\":\"000123\",\"channel\":\"ch\",\"token\":\"token\",\"app_id\":\"app\"}}");
    session_t ses;
    assert(parse_session(&ses, p, "dev", false) && !strcmp(ses.uid, "000123"));
    assert(!parse_session(&ses, p, "dev", true) && !strcmp(ses.id, "conv_0"));
    cJSON *vision = cJSON_AddObjectToObject(p, "vision");
    cJSON_AddStringToObject(vision, "status", "starting");
    assert(parse_session(&ses, p, "dev", true));
    assert(!parse_session(&ses, p, "other", true));
    assert(!parse_session(&ses, p, "dev", false));
    assert(!valid_id("a/b") && !valid_id("a\nb"));
    cJSON_ReplaceItemInObject(vision, "status", cJSON_CreateString("off"));
    assert(observation(p) == OBS_OFF && !parse_session(&ses, p, "dev", true));
    cJSON_ReplaceItemInObject(vision, "status", cJSON_CreateString("observing"));
    cJSON_ReplaceItemInObject(cJSON_GetObjectItem(p, "rtc"), "uid", cJSON_CreateNumber(123));
    assert(!parse_session(&ses, p, "dev", true));
    cJSON_Delete(p);
    assert(!should_end_video(12000, 9000, 2000));
    assert(should_end_video(12000, 8000, 2000));
    assert(should_end_video(14000, 13000, 2000));
    puts("OK: JPEG packing, rotation, bounds, opt-in, cloud 3A, AI QoS, RTC identity, heartbeat and fail-closed stop");
}
