#pragma once
#include "protocol.h"
#ifdef __cplusplus
extern "C" {
#endif
bool rtc_start(const session_t *s);
bool rtc_running(void);
int64_t rtc_last_video_ms(void);
void rtc_stop(void);
#ifdef __cplusplus
}
#endif
