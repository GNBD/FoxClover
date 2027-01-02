/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.13 — [EXPERIMENTAL] internal RF/EMI coupled melody emitter.
 *
 * There is no DAC wired to the speaker on the stock ATS-Mini, so this
 * experiment drives one spare case-internal pin (GPIO 11..14 only) with an
 * LEDC square-wave carrier in the LW / MW / SW range and on-off keys (AM)
 * that carrier at the requested audio pitch: a 1 MHz gptimer alarm toggles
 * the pad output enable every half audio period (50% square wave), while an
 * esp_timer one-shot advances the note durations. The result is a very weak
 * harmonic that an AM/SW receiver (including the radio's own SI4732
 * loop/antenna) may pick up as a chiptune melody.
 *
 *   - Root only, off by default, no external antenna/wire (case-internal
 *     coupling experiment only; local radiation rules apply).
 *   - Playback is fully asynchronous: the Lua task is never blocked.
 *   - Never touches eFuse / Secure Boot.
 *
 * This header has no ESP-IDF includes so the policy helpers stay
 * host-testable.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RF_TONE_PIN_FIRST        11
#define RF_TONE_PIN_LAST         14
#define RF_TONE_CARRIER_MIN      100000u    /* 100 kHz */
#define RF_TONE_CARRIER_MAX      30000000u  /* 30 MHz */
#define RF_TONE_CARRIER_DEFAULT  200000u    /* 200 kHz (quiet LW spot) */
#define RF_TONE_MAX_NOTES        64
#define RF_TONE_MAX_MS           60000u
#define RF_TONE_TOTAL_MS_MAX     600000u
#define RF_TONE_MAX_HZ           20000u
#define RF_TONE_OOK_MIN_HZ       20u     /* lowest pitch applied to OOK gate */
#define RF_TONE_OOK_MAX_HZ       5000u   /* AM audio band / 1 MHz ISR load clamp */

typedef struct {
    uint16_t hz;    /* 0 = rest (carrier gated off), else tone frequency */
    uint16_t ms;    /* duration in milliseconds */
} rf_note_t;

static inline bool rf_tone_pin_allowed(int pin)
{
    return pin >= RF_TONE_PIN_FIRST && pin <= RF_TONE_PIN_LAST;
}

static inline bool rf_tone_carrier_ok(uint32_t hz)
{
    return hz >= RF_TONE_CARRIER_MIN && hz <= RF_TONE_CARRIER_MAX;
}

static inline uint32_t rf_tone_carrier_default(uint32_t hz)
{
    return (hz == 0) ? RF_TONE_CARRIER_DEFAULT : hz;
}

/* LEDC duty resolution (bits, 1..10) for a carrier frequency given the
   timer source clock. The PWM frequency is src / (div * 2^bits) with
   div >= 1, so the largest usable resolution is floor(log2(src / f)).
   Returns 0 when the carrier cannot be produced from src_hz. */
static inline int rf_tone_duty_bits(uint32_t carrier_hz, uint32_t src_hz)
{
    if (carrier_hz == 0 || src_hz == 0 || carrier_hz > src_hz) {
        return 0;
    }
    uint64_t div = (uint64_t)src_hz / (uint64_t)carrier_hz;
    if (div < 2) {
        return 0;
    }
    int bits = 1;
    while (bits < 10 && ((uint64_t)1 << (bits + 1)) <= div) {
        ++bits;
    }
    return bits;
}

/* Audio pitch actually applied to the OOK gate: clamped to the audible AM
   band so a stray value cannot flood the 1 MHz gptimer alarm ISR (half
   periods stay within 100 us .. 25 ms). 0 stays 0 (rest). */
static inline uint16_t rf_tone_ook_hz(uint16_t hz)
{
    if (hz == 0) {
        return 0;
    }
    if (hz < RF_TONE_OOK_MIN_HZ) {
        return (uint16_t)RF_TONE_OOK_MIN_HZ;
    }
    if (hz > RF_TONE_OOK_MAX_HZ) {
        return (uint16_t)RF_TONE_OOK_MAX_HZ;
    }
    return hz;
}

/* Half period of the 50% OOK gate in microseconds (1 MHz gptimer tick),
   rounded to the nearest microsecond: 440 Hz -> 1136 us, 880 Hz -> 568 us,
   rest (0) -> 0. */
static inline uint32_t rf_tone_ook_half_us(uint16_t hz)
{
    uint32_t h = rf_tone_ook_hz(hz);
    if (h == 0) {
        return 0;
    }
    return (500000u + h / 2u) / h;
}

static inline bool rf_note_ok(uint16_t hz, uint16_t ms)
{
    return hz <= RF_TONE_MAX_HZ && ms >= 1 && ms <= RF_TONE_MAX_MS;
}

static inline bool rf_notes_ok(const rf_note_t *notes, int n)
{
    if (!notes || n < 1 || n > RF_TONE_MAX_NOTES) {
        return false;
    }
    uint32_t total = 0;
    for (int i = 0; i < n; ++i) {
        if (!rf_note_ok(notes[i].hz, notes[i].ms)) {
            return false;
        }
        total += notes[i].ms;
        if (total > RF_TONE_TOTAL_MS_MAX) {
            return false;
        }
    }
    return true;
}

/* C API (rf_tone.c). All start functions return true on success or write
   a short reason into err and return false. Root permission is checked by
   the Lua layer before these are called. */
bool rf_tone_tone(uint16_t hz, uint16_t ms, int pin, uint32_t carrier_hz,
                  char *err, size_t nerr);
bool rf_tone_play(const rf_note_t *notes, int n, int pin, uint32_t carrier_hz,
                  char *err, size_t nerr);
void rf_tone_stop(void);
void rf_tone_cleanup(void);          /* stop + release timer (add-on exit) */
bool rf_tone_pin_busy(int pin);      /* carrier is driving this pin */
bool rf_tone_active(void);
int  rf_tone_active_pin(void);
int  rf_tone_free_pin(void);         /* first free GPIO 11..14, or -1 */

#ifdef __cplusplus
}
#endif
