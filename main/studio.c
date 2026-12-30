#include "studio.h"
#include "board.h"
#include <string.h>
#include <stdio.h>
#include "esp_http_client.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_random.h"
#include "esp_log.h"

bool studio_configured(void) {
    return STUDIO_BASE[0] != '\0';
}

#define MAX_REPLY 16384
typedef struct {
    size_t len;
    bool overflow;
    char bytes[MAX_REPLY + 1];
} reply_t;

static esp_err_t receive(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data_len <= 0)
        return ESP_OK;
    reply_t *buf = event->user_data;
    if (buf->overflow || (size_t)event->data_len > MAX_REPLY - buf->len) {
        buf->overflow = true;
        return ESP_FAIL;
    }
    memcpy(buf->bytes + buf->len, event->data, event->data_len);
    buf->len += event->data_len;
    return ESP_OK;
}

// One task owns all HTTPS calls. Never log URLs containing IDs, bodies, tokens or pairing codes.
static client_status_t call(esp_http_client_method_t verb, const char *path, const char *scheme,
                            const char *token, const char *body, int timeout, cJSON **result) {
    *result = NULL;
    if (!studio_configured())
        return CLIENT_BAD_RESPONSE;
    char url[320], header[DEVICE_TOKEN_BYTES + 12];
    if (snprintf(url, sizeof url, "%s%s", STUDIO_BASE, path) >= (int)sizeof url)
        return CLIENT_BAD_RESPONSE;
    reply_t *reply = calloc(1, sizeof(*reply));
    if (!reply)
        return CLIENT_RETRY;
    esp_http_client_config_t cfg = {.url = url,
                                    .method = verb,
                                    .timeout_ms = timeout,
                                    .disable_auto_redirect = true,
                                    .crt_bundle_attach = esp_crt_bundle_attach,
                                    .event_handler = receive,
                                    .user_data = reply,
                                    .buffer_size = 2048,
                                    .buffer_size_tx = 1536};
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    client_status_t state = CLIENT_RETRY;
    if (!client)
        goto done;
    if (token) {
        if (!*token || strpbrk(token, "\r\n") ||
            snprintf(header, sizeof header, "%s %s", scheme, token) >= (int)sizeof header ||
            esp_http_client_set_header(client, "Authorization", header) != ESP_OK)
            goto done;
    }
    if (body && (esp_http_client_set_header(client, "Content-Type", "application/json") != ESP_OK ||
                 esp_http_client_set_post_field(client, body, (int)strlen(body)) != ESP_OK))
        goto done;
    esp_err_t err = esp_http_client_perform(client);
    int http = esp_http_client_get_status_code(client);
    if (err != ESP_OK || reply->overflow || !esp_http_client_is_complete_data_received(client)) {
        ESP_LOGW("studio", "transport incomplete (%s), status=%d", esp_err_to_name(err), http);
        state = CLIENT_UNKNOWN;
        goto done;
    }
    cJSON *root = cJSON_ParseWithLengthOpts(reply->bytes, reply->len + 1, NULL, true);
    const cJSON *error = cJSON_GetObjectItemCaseSensitive(root, "error");
    if (http == 401 || equals(error, "code", "DEVICE_NOT_BOUND"))
        state = CLIENT_UNBOUND;
    else if (http == 409)
        state = CLIENT_CONFLICT;
    else if (http == 400 || http == 403 || http == 404)
        state = CLIENT_UNSUPPORTED;
    else if (http >= 200 && http < 300) {
        *result = cJSON_DetachItemFromObjectCaseSensitive(root, "data");
        state = cJSON_IsObject(*result) ? CLIENT_OK : CLIENT_BAD_RESPONSE;
    }
    if (state != CLIENT_OK)
        ESP_LOGW("studio", "HTTP %d, result=%d", http, state);
    cJSON_Delete(root);
done:
    if (client)
        esp_http_client_cleanup(client);
    explicit_bzero(header, sizeof header);
    explicit_bzero(reply, sizeof(*reply));
    free(reply);
    return state;
}

static unsigned poll_delay(cJSON *data, unsigned fallback) {
    cJSON *v = cJSON_GetObjectItemCaseSensitive(data, "poll_after_seconds");
    return cJSON_IsNumber(v) && v->valueint >= 1 && v->valueint <= 120 ? (unsigned)v->valueint
                                                                       : fallback;
}
client_status_t studio_pair(credentials_t *a) {
    char body[180];
    int n = snprintf(body, sizeof body,
                     "{\"device_id\":\"%s\",\"hardware_model\":\"%s\",\"firmware_version\":\"%s\"}",
                     a->device, board_model(), esp_app_get_description()->version);
    if (n < 0 || (size_t)n >= sizeof body)
        return CLIENT_BAD_RESPONSE;
    cJSON *data;
    client_status_t rc = call(HTTP_METHOD_POST, "/devices/pair-codes", NULL, NULL, body, 6000, &data);
    if (rc == CLIENT_OK) {
        if (!equals(data, "device_id", a->device) || !field(data, "code", a->code, sizeof a->code) ||
            strlen(a->code) != 6 || strspn(a->code, "0123456789") != 6 ||
            !field(data, "pair_token", a->pair_token, sizeof a->pair_token))
            rc = CLIENT_BAD_RESPONSE;
        a->poll_seconds = poll_delay(data, 3);
    }
    cJSON_Delete(data);
    return rc;
}
client_status_t studio_poll(credentials_t *a) {
    char path[120];
    snprintf(path, sizeof path, "/devices/%s/binding-status", a->device);
    bool pairing = !a->device_token[0];
    cJSON *data;
    client_status_t rc = call(HTTP_METHOD_GET, path, pairing ? "Pair" : "Device",
                              pairing ? a->pair_token : a->device_token, NULL, 4500, &data);
    if (rc == CLIENT_OK) {
        a->poll_seconds = poll_delay(data, pairing ? 3 : 30);
        if (!equals(data, "device_id", a->device))
            rc = CLIENT_BAD_RESPONSE;
        else if (equals(data, "status", "bound")) {
            if (pairing && !field(data, "device_token", a->device_token, sizeof a->device_token))
                rc = CLIENT_PENDING;
        } else if (equals(data, "status", "pending"))
            rc = CLIENT_PENDING;
        else if (equals(data, "status", "unbound") || equals(data, "status", "expired"))
            rc = CLIENT_UNBOUND;
        else
            rc = CLIENT_BAD_RESPONSE;
    }
    cJSON_Delete(data);
    return rc;
}
static void uuid4(char id[37]) {
    uint8_t r[16];
    esp_fill_random(r, sizeof r);
    r[6] = (r[6] & 15) | 64;
    r[8] = (r[8] & 63) | 128;
    static const char hex[] = "0123456789abcdef";
    unsigned j = 0;
    for (unsigned i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            id[j++] = '-';
        id[j++] = hex[r[i] >> 4];
        id[j++] = hex[r[i] & 15];
    }
    id[j] = 0;
}
client_status_t studio_start(const credentials_t *a, bool vision, session_t *s) {
    char path[120], body[384], uuid[37];
    memset(s, 0, sizeof(*s));
    uuid4(uuid);
    if (!start_payload(body, sizeof body, vision ? uuid : NULL))
        return CLIENT_BAD_RESPONSE;
    snprintf(path, sizeof path, "/devices/%s/conversations/start", a->device);
    cJSON *data;
    client_status_t rc = call(HTTP_METHOD_POST, path, "Device", a->device_token, body, 20000, &data);
    if (rc == CLIENT_OK && !parse_session(s, data, a->device, vision))
        rc = CLIENT_BAD_RESPONSE;
    cJSON_Delete(data);
    return rc;
}
client_status_t studio_heartbeat(const credentials_t *a, const char *id, bool published,
                                 observation_t *out) {
    char path[176];
    snprintf(path, sizeof path, "/devices/%s/conversations/%s/vision/heartbeat", a->device, id);
    cJSON *data;
    client_status_t rc =
        call(HTTP_METHOD_PUT, path, "Device", a->device_token,
             published ? "{\"video_published\":true}" : "{\"video_published\":false}", 3000, &data);
    *out = observation(data);
    if (rc == CLIENT_OK && *out == OBS_INVALID)
        rc = CLIENT_BAD_RESPONSE;
    cJSON_Delete(data);
    return rc;
}
client_status_t studio_stop(const credentials_t *a, const char *id) {
    if (!valid_id(id))
        return CLIENT_BAD_RESPONSE;
    char path[120], body[160];
    snprintf(path, sizeof path, "/devices/%s/conversations/stop", a->device);
    snprintf(body, sizeof body, "{\"conversation_id\":\"%s\",\"reason\":\"device_hangup\"}", id);
    cJSON *data;
    client_status_t rc = call(HTTP_METHOD_POST, path, "Device", a->device_token, body, 5500, &data);
    if (rc == CLIENT_OK &&
        !equals(cJSON_GetObjectItemCaseSensitive(data, "conversation"), "status", "ended"))
        rc = CLIENT_BAD_RESPONSE;
    cJSON_Delete(data);
    return rc;
}
