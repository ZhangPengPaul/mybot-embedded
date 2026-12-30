// SPDX-License-Identifier: Apache-2.0
#include "agent_state.h"
#include "cJSON.h"
#include <string.h>

bool agent_state_parse(const char *channel, const char *sender, const char *expected_channel,
                       const char *expected_sender, const void *bytes, size_t length,
                       agent_state_event_t *event) {
    if (!channel || !sender || !expected_channel || !expected_sender || !*sender || !*channel ||
        strcmp(channel, expected_channel) || strcmp(sender, expected_sender) || !bytes || !event ||
        length == 0 || length > 512)
        return false;
    const char *data = bytes;
    if (data[length - 1] == 0)
        --length;
    if (!length || memchr(data, '\0', length))
        return false;
    // Bound the callback's stack use before cJSON traverses the envelope.
    unsigned opens = 0;
    for (size_t i = 0; i < length; i++)
        if ((data[i] == '{' || data[i] == '[') && ++opens > 5)
            return false;
    const char *end = NULL;
    cJSON *o = cJSON_ParseWithLengthOpts(data, length, &end, 0);
    if (!o)
        return false;
    while (end < data + length && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n'))
        ++end;
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(o, "event_type");
    const cJSON *payload = cJSON_GetObjectItemCaseSensitive(o, "payload");
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(payload, "value");
    const cJSON *ts = cJSON_GetObjectItemCaseSensitive(payload, "timestamp");
    if (!ts)
        ts = cJSON_GetObjectItemCaseSensitive(o, "event_ms");
    bool ok = false;
    if (end == data + length && cJSON_IsString(type) && cJSON_IsObject(payload) &&
        cJSON_IsBool(value) && cJSON_IsNumber(ts) && ts->valuedouble >= 1 &&
        ts->valuedouble < 9007199254740992.0 && (double)(uint64_t)ts->valuedouble == ts->valuedouble) {
        const char *name = type->valuestring;
        agent_activity_t state = !strcmp(name, "state.listening")  ? AGENT_LISTENING
                                 : !strcmp(name, "state.thinking") ? AGENT_THINKING
                                 : !strcmp(name, "state.speaking") ? AGENT_SPEAKING
                                                                   : AGENT_QUIET;
        if (state != AGENT_QUIET) {
            *event = (agent_state_event_t){
                .kind = state, .active = cJSON_IsTrue(value), .timestamp = (uint64_t)ts->valuedouble};
            ok = true;
        }
    }
    cJSON_Delete(o);
    return ok;
}
