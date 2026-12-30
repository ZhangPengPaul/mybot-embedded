#pragma once
#include "ui_text.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    UI_BOOT,
    UI_WIFI,
    UI_WAIT,
    UI_PAIR,
    UI_READY,
    UI_CONNECTING,
    UI_VOICE,
    UI_CAMERA,
    UI_OBSERVING,
    UI_DEGRADED,
    UI_STOPPING,
    UI_ERROR,
    UI_VIDEO_START,
    UI_NOTICE,
    UI_BYE,
    UI_FIRST_WIFI
} screen_state_t;
typedef enum { ACT_NONE, ACT_VOICE, ACT_VISION, ACT_STOP, ACT_WIFI, ACT_DISMISS } action_t;
typedef enum { AGENT_QUIET, AGENT_LISTENING, AGENT_THINKING, AGENT_SPEAKING } agent_activity_t;
typedef struct {
    uint64_t timestamp;
    agent_activity_t kind;
    bool active;
} agent_state_event_t;
void board_agent_state(const agent_state_event_t *event);
const char *board_model(void);
bool board_init(void);
ui_language_t board_language(void);
void board_show(screen_state_t state, const char *detail);
action_t board_action(unsigned wait_ms);
bool board_cancelled(void);
bool board_mic_muted(void);
void board_clear_cancel(void);
bool board_audio_open(void);
// Counts are frames. Capture uses MYBOT_CAPTURE_CHANNELS samples per frame, MIC first
// and a synchronous playback reference second for cloud AEC. Playback stays mono.
int board_record(int16_t *samples, int frames);
int board_play(const int16_t *samples, int frames);
void board_audio_close(void);
bool board_camera_open(void);
// The returned JPEG is valid until the next read/close. A skipped frame has size 0.
int board_camera_read(const uint8_t **data, size_t *size);
void board_camera_close(void);
#ifdef __cplusplus
}
#endif
