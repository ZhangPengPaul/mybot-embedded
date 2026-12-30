// SPDX-License-Identifier: Apache-2.0
#include <stdint.h>
#include <stdio.h>
#include <assert.h>

// Use the same rounding hook LVGL invokes on the dirty area AND on each
// candidate stripe height in lv_refr.c/get_max_row.
typedef struct {
    int32_t x1, y1, x2, y2;
} lv_area_t;
#include "panel_grid.h"
static void align_pixels(lv_area_t *a) {
    mosaico_align_bounds(&a->x1, &a->y1, &a->x2, &a->y2);
}
static void region(int left, int top, int width, int height) {
    lv_area_t a = {left, top, left + width - 1, top + height - 1};
    align_pixels(&a);
    int stride = a.x2 - a.x1 + 1;
    int h = a.y2 - a.y1 + 1;
    assert(a.x1 >= 0 && a.y1 >= 0 && a.x2 < 480 && a.y2 < 480);
    assert(a.x1 <= left && a.y1 <= top && stride >= width && h >= height);
    int limit = 480 * 40 / stride, rows = limit < h ? limit : h;
    for (;;) {
        lv_area_t z = {0, 0, 0, rows - 1};
        align_pixels(&z);
        if (z.y2 + 1 <= limit && z.y2 + 1 <= h) {
            rows = z.y2 + 1;
            break;
        }
        assert(--rows > 0);
    }
    if (width == 312 || width == 320)
        printf("preview width=%d rows=%d\n", width, rows);
    int covered = 0;
    for (int start = a.y1; start <= a.y2; start += rows) {
        int count = a.y2 - start + 1 < rows ? a.y2 - start + 1 : rows;
        assert((a.x1 % 4) == 0 && (stride % 4) == 0);
        assert((start % 4) == 0 && (count % 4) == 0);
        assert(stride * count <= 480 * 40);
        covered += count;
    }
    assert(covered == h);
}
int main(void) {
    region(12, 52, 312, 412);
    region(8, 52, 320, 412);
    region(292, 28, 188, 224);
    region(0, 0, 480, 480);
    region(76, 30, 328, 310);
    region(72, 37, 336, 305);
    for (int i = 1; i < 480; i++)
        region(0, 3, i, 469);
    puts("OK: inclusive LCD bounds, 4x4 rounding, partial flush coverage");
}
