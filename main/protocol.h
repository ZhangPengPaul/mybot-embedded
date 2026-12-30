#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cJSON.h"
#ifdef __cplusplus
extern "C" {
#endif

#define HEALTH_INTERVAL_MS 5000
#define VIDEO_STALE_MS 4000
#define HEARTBEAT_LOST_MS 12000
#define DEVICE_TOKEN_BYTES 512

typedef struct {
    char id[65], app[65], channel[65], uid[65], agent[65], token[4096];
    bool vision;
} session_t;

typedef enum { OBS_STARTING, OBS_WATCHING, OBS_PAUSED, OBS_OFF, OBS_INVALID } observation_t;
bool field(const cJSON *obj, const char *key, char *dest, size_t cap);
bool equals(const cJSON *obj, const char *key, const char *expected);
bool valid_id(const char *s);
bool parse_session(session_t *out, const cJSON *data, const char *device, bool vision);
observation_t observation(const cJSON *data);
bool start_payload(char *out, size_t capacity, const char *request_id);
bool should_end_video(int64_t now, int64_t last_frame, int64_t last_ack);
#ifdef __cplusplus
}
#endif
