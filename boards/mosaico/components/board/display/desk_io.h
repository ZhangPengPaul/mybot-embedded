// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int desk_volume(void);
bool desk_volume_set(int volume);
void desk_meter(bool speaker, const int16_t *pcm, int count, int channels);
void desk_preview(const uint8_t *src, size_t bytes, unsigned stride, bool rotate);
void desk_preview_end(void);
