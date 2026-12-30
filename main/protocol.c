#include "protocol.h"
#include "board_audio_config.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static const char *str(const cJSON *obj, const char *key) {
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj, key));
}
bool field(const cJSON *obj, const char *key, char *dest, size_t cap) {
    const char *v = str(obj, key);
    if (!v || !*v || strlen(v) >= cap || strpbrk(v, "\r\n"))
        return false;
    memcpy(dest, v, strlen(v) + 1);
    return true;
}
bool equals(const cJSON *obj, const char *key, const char *expected) {
    const char *v = str(obj, key);
    return v && !strcmp(v, expected);
}
bool valid_id(const char *s) {
    if (!s || !*s)
        return false;
    for (; *s; ++s)
        if (!isalnum((unsigned char)*s) && *s != '-' && *s != '_')
            return false;
    return true;
}
observation_t observation(const cJSON *data) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(data, "vision");
    if (equals(v, "status", "starting"))
        return OBS_STARTING;
    if (equals(v, "status", "observing"))
        return OBS_WATCHING;
    if (equals(v, "status", "degraded"))
        return OBS_PAUSED;
    if (equals(v, "status", "off"))
        return OBS_OFF;
    return OBS_INVALID;
}
bool parse_session(session_t *s, const cJSON *data, const char *device, bool vision) {
    memset(s, 0, sizeof(*s));
    // Preserve a valid ID even when a later field fails validation. Stop the allocated cloud session.
    if (!equals(data, "device_id", device) || !field(data, "conversation_id", s->id, sizeof s->id) ||
        !valid_id(s->id)) {
        s->id[0] = 0;
        return false;
    }
    if (!equals(data, "mode", "device") || !equals(data, "status", "started") ||
        !equals(data, "data_channel", "rtm") || equals(data, "voice_agent_type", "v2vt"))
        return false;
    if (vision ? observation(data) >= OBS_OFF : cJSON_HasObjectItem(data, "vision"))
        return false;
    s->vision = vision;
    const cJSON *r = cJSON_GetObjectItemCaseSensitive(data, "rtc");
    return field(r, "app_id", s->app, sizeof s->app) &&
           field(r, "channel", s->channel, sizeof s->channel) &&
           field(r, "uid", s->uid, sizeof s->uid) &&
           field(data, "agent_uid", s->agent, sizeof s->agent) && strcmp(s->uid, s->agent) &&
           field(r, "token", s->token, sizeof s->token);
}
bool start_payload(char *out, size_t capacity, const char *request_id) {
    if (request_id && (!valid_id(request_id) || strlen(request_id) != 36))
        return false;
    const char *media = request_id
                            ? "\"vision_version\":1,\"vision_consent\":true,\"start_request_id\":\""
                            : "\"camera_disabled\":true";
    int n = snprintf(
        out, capacity,
        "{\"trigger\":\"button\",\"audio\":{\"sample_rate\":16000,\"channels\":%d,\"bit_depth\":16,"
        "\"codec\":\"G722\",\"p_time\":60},\"features\":{\"cloud_aec\":%s,\"ai_qos\":%s,"
        "\"show_transcript\":false},%s%s%s}",
        MYBOT_CAPTURE_CHANNELS, MYBOT_CLOUD_AEC ? "true" : "false", MYBOT_AI_QOS ? "true" : "false",
        media, request_id ? request_id : "", request_id ? "\"" : "");
    return n > 0 && (size_t)n < capacity;
}
bool should_end_video(int64_t now, int64_t last_frame, int64_t last_ack) {
    return now - last_frame >= VIDEO_STALE_MS || now - last_ack >= HEARTBEAT_LOST_MS;
}
