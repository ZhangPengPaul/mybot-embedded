#pragma once
#include "protocol.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    CLIENT_OK,
    CLIENT_PENDING,
    CLIENT_RETRY,
    CLIENT_UNBOUND,
    CLIENT_CONFLICT,
    CLIENT_UNSUPPORTED,
    CLIENT_BAD_RESPONSE,
    CLIENT_UNKNOWN
} client_status_t;

typedef struct {
    char device[32];
    char device_token[DEVICE_TOKEN_BYTES];
    char pair_token[DEVICE_TOKEN_BYTES];
    char code[7];
    unsigned poll_seconds;
} credentials_t;
bool studio_configured(void);
client_status_t studio_pair(credentials_t *auth);
client_status_t studio_poll(credentials_t *auth);
client_status_t studio_start(const credentials_t *auth, bool vision, session_t *session);
client_status_t studio_heartbeat(const credentials_t *auth, const char *id, bool published,
                                 observation_t *out);
client_status_t studio_stop(const credentials_t *auth, const char *id);
#ifdef __cplusplus
}
#endif
