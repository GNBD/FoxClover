/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.9 — pure UI motion helpers (no ESP-IDF / display dependency).
 *
 *   - anim_ease(t)            ease-out cubic on a 0..1000 integer scale
 *   - anim_time_t(el, dur)    linear 0..1000 progress from absolute elapsed time
 *   - anim_time_ease(el, dur) anim_ease(anim_time_t(el, dur))
 *   - ui_meter_*              Q8 fixed-point low-pass for the RSSI/SNR bars
 *
 * Everything here is integer-only so the exact same math runs on the device
 * and in the host test harness (test/host/test_v229.py).
 *
 * This source file is licensed under the MIT License.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ease-out cubic (정수 연산: 부동소수 없이 0..1000 스케일).
 * t = 0 -> 0, t = 1000 -> 1000, t 범위 밖은 양끝으로 고정. */
static inline int anim_ease(int t)
{
    if (t <= 0) {
        return 0;
    }
    if (t >= 1000) {
        return 1000;
    }
    int u = 1000 - t;
    int e = 1000 - (u * u * u) / 1000000;
    return e;
}

/* 절대 경과 시간(elapsed_us) -> 0..1000 선형 진행률.
 * 프레임을 건너뛰어도(느린 flush) 위치가 늘어지지 않고 제자리로 따라온다. */
static inline int anim_time_t(int64_t elapsed_us, int64_t dur_us)
{
    if (elapsed_us <= 0 || dur_us <= 0) {
        return 0;
    }
    if (elapsed_us >= dur_us) {
        return 1000;
    }
    return (int)((elapsed_us * 1000) / dur_us);
}

static inline int anim_time_ease(int64_t elapsed_us, int64_t dur_us)
{
    return anim_ease(anim_time_t(elapsed_us, dur_us));
}

/* ---- 신호 미터(RSSI / SNR) 감쇠: Q8 고정소수점 (값 × 256) ---------------
 * 값 범위는 0..63 (SI4732 RSSI/SNR 단위). int16_t 하나에 들어간다. */
#define UI_METER_Q8    256
#define UI_METER_MAX   63

static inline int ui_meter_clamp(int v)
{
    if (v < 0) {
        return 0;
    }
    if (v > UI_METER_MAX) {
        return UI_METER_MAX;
    }
    return v;
}

/* 목표값으로 즉시 스냅 (첫 샘플 / 밴드·주파수·모드 변경 / 애니메이션 꺼짐) */
static inline int16_t ui_meter_snap(int target)
{
    return (int16_t)(ui_meter_clamp(target) * UI_METER_Q8);
}

/* 한 슬롯(약 10–17 ms) 저역 통과 한 걸음: alpha = 1/3.
 * 목표를 넘지 않고 단조 수렴하며, |차이| ≤ 3/256 이면 목표에 정확히 닿는다.
 * anim_on == false 이면 즉시 목표값으로 스냅한다. */
static inline int16_t ui_meter_step(int16_t q8, int target, bool anim_on)
{
    int16_t tgt = ui_meter_snap(target);
    if (!anim_on) {
        return tgt;
    }
    int d = (int)tgt - (int)q8;
    if (d <= 3 && d >= -3) {
        return tgt;
    }
    return (int16_t)((int)q8 + d / 3);
}

/* Q8 -> 표시 정수 (0..63, 반올림) */
static inline int ui_meter_value(int16_t q8)
{
    if (q8 <= 0) {
        return 0;
    }
    int v = ((int)q8 + UI_METER_Q8 / 2) >> 8;
    return ui_meter_clamp(v);
}

#ifdef __cplusplus
}
#endif
