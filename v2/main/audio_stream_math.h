/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Pure in-place PCM helpers for the internet audio engine (audio_stream.c).
 * No ESP-IDF headers: the same functions are compiled into the firmware and
 * the host unit test (test/host/test_v225.py, audio_stream math harness).
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Scale n int16 samples in place by vol (0..100). Multiply in int32 first;
   truncation toward zero divides by 100. */
static inline void as_scale_i16(int16_t *pcm, int n, int vol)
{
    if (!pcm || n <= 0) {
        return;
    }
    if (vol < 0) {
        vol = 0;
    }
    if (vol > 100) {
        vol = 100;
    }
    for (int i = 0; i < n; ++i) {
        pcm[i] = (int16_t)(((int32_t)pcm[i] * vol) / 100);
    }
}

/* Expand mono pcm[0..samples-1] into interleaved stereo L,R in the same
   buffer. Back-to-front so pcm[2*i] never overwrites an unread source. */
static inline void as_mono_to_stereo(int16_t *pcm, int samples)
{
    if (!pcm || samples <= 0) {
        return;
    }
    for (int i = samples - 1; i >= 0; --i) {
        int16_t s = pcm[i];
        pcm[2 * i] = s;
        pcm[2 * i + 1] = s;
    }
}

#ifdef __cplusplus
}
#endif
