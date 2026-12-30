// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// Stable values stored in display preferences. Unknown or missing values use English.
typedef enum { UI_ENGLISH = 0, UI_CHINESE = 1 } ui_language_t;
typedef enum {
#define UI_STRING(id, en, zh) TXT_##id,
#include "ui_strings.def"
#undef UI_STRING
    TXT_COUNT
} ui_text_id_t;

ui_language_t ui_language_from_pref(uint8_t value);
const char *ui_text(ui_language_t language, ui_text_id_t id);

#ifdef __cplusplus
}
#endif
