#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Preserve the H2 UYVY byte layout for the S31 JPEG engine (pixel_reverse off).
// Rotation transposes the dimensions. Source and destination must not overlap.
bool frame_pack(const uint8_t *src, size_t bytes, unsigned width, unsigned height, unsigned stride,
                bool rotate, uint8_t *dst, size_t capacity);

enum { PREVIEW_SHORT = 300, PREVIEW_LONG = 400, PREVIEW_PIXELS = PREVIEW_SHORT * PREVIEW_LONG };
bool frame_preview(const uint8_t *src, size_t bytes, unsigned stride, bool rotate, uint16_t *dst,
                   size_t pixels);
