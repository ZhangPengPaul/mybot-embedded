// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdint.h>

// LVGL uses inclusive endpoints. This runs on both the area and LVGL's
// tentative row count. On CO5300 keep the origin AND extent on a four-pixel
// grid. Otherwise a 312-wide region can be flushed in odd 61-row stripes.
static inline void mosaico_align_bounds(int32_t *x1, int32_t *y1, int32_t *x2, int32_t *y2) {
    *x1 &= ~3;
    *y1 &= ~3;
    *x2 |= 3;
    *y2 |= 3;
}
