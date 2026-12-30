// SPDX-License-Identifier: Apache-2.0
#include "ui_text.h"

ui_language_t ui_language_from_pref(uint8_t value) {
    return value == UI_CHINESE ? UI_CHINESE : UI_ENGLISH;
}

const char *ui_text(ui_language_t language, ui_text_id_t id) {
    static const char *const strings[TXT_COUNT][2] = {
#define UI_STRING(id, en, zh) [TXT_##id] = {en, zh},
#include "ui_strings.def"
#undef UI_STRING
    };
    if ((unsigned)id >= TXT_COUNT)
        return "";
    return strings[id][language == UI_CHINESE];
}
