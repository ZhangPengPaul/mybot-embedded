#include "frame.h"
#include <string.h>

bool frame_pack(const uint8_t *src, size_t bytes, unsigned w, unsigned h, unsigned stride, bool rotate,
                uint8_t *dst, size_t capacity) {
    if (!src || !dst || !w || !h || (w | h) & 1 || w > 2048 || h > 2048 || stride < w * 2 ||
        bytes / h < stride || capacity < w * h * 2)
        return false;
    if (!rotate) {
        for (unsigned y = 0; y < h; ++y)
            memcpy(dst + (size_t)y * w * 2, src + (size_t)y * stride, w * 2);
        return true;
    }
    // In a CCW rotation a horizontal pair of output pixels comes from adjacent
    // source rows. Average their chroma instead of swapping luma and chroma.
    for (unsigned block = 0; block < w; block += 16) {
        for (unsigned y = 0; y < h; y += 2) {
            for (unsigned x = block; x < w && x < block + 16; x += 2) {
                const uint8_t *p = src + (size_t)stride * y + 2 * x;
                const uint8_t *q = p + stride;
                uint8_t *left = dst + ((w - 1 - x) * h + y) * 2;
                uint8_t *right = left - h * 2;
                // Each output pair is U, Y0, V, Y1. Keep luma at odd byte offsets.
                left[0] = right[0] = (p[0] + q[0]) / 2;
                left[2] = right[2] = (p[2] + q[2]) / 2;
                left[1] = p[1];
                left[3] = q[1];
                right[1] = p[3];
                right[3] = q[3];
            }
        }
    }
    return true;
}

// The LCD path is sampled directly from the borrowed DVP frame. It never
// modifies the sensor data, encoder input or the JPEG submitted to RTSA.
static inline int clamp8(int value) {
    return value < 0 ? 0 : value > 255 ? 255 : value;
}
static inline uint16_t pixel565(const uint8_t *row, unsigned x) {
    const uint8_t *pair = row + (x & ~1u) * 2;
    int y = (row[x * 2 + 1] - 16) * 298 + 128, u = pair[0] - 128, v = pair[2] - 128;
    unsigned r = clamp8((y + 409 * v) >> 8), g = clamp8((y - 100 * u - 208 * v) >> 8),
             b = clamp8((y + 516 * u) >> 8);
    return (uint16_t)(((r & 248) << 8) | ((g & 252) << 3) | (b >> 3));
}
bool frame_preview(const uint8_t *src, size_t bytes, unsigned stride, bool rotate, uint16_t *dst,
                   size_t pixels) {
    if (!src || !dst || stride < 1280 || bytes / 480 < stride || pixels < PREVIEW_PIXELS)
        return false;
    // Pixel centres at a 5:8 reduction. Tile across columns to retain locality
    // for both PSRAM surfaces while transposing the 640x480 sensor image.
    const unsigned block = rotate ? 20 : PREVIEW_LONG;
    for (unsigned col = 0; col < PREVIEW_LONG; col += block) {
        for (unsigned y = 0; y < PREVIEW_SHORT; y++) {
            const uint8_t *row = src + ((y * 8 + 4) / 5) * (size_t)stride;
            for (unsigned x = col; x < col + block; x++) {
                unsigned offset =
                    rotate ? (PREVIEW_LONG - 1 - x) * PREVIEW_SHORT + y : y * PREVIEW_LONG + x;
                dst[offset] = pixel565(row, (x * 8 + 4) / 5);
            }
        }
    }
    return true;
}
