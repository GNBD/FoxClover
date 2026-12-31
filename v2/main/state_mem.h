/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Pure rules for the per-band and per-mode state memory (Phase 3 item 16)
 * plus the QUICK item bitmask helpers (item 19).
 *
 * No ESP-IDF headers: the same header is used by radio.c / save.c / ui_quick.c
 * and by the host unit test (test/host/test_phase3_pure.c).
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>

#define STATE_MEM_BANDS 16

/* Per-mode settings remembered for each of the 4 modes:
   slot 0 = FM, 1 = AM, 2 = LSB, 3 = USB (== radio_mode_t value). */
typedef struct {
    uint8_t valid;
    uint8_t bw;            /* bandwidth code (slot max: FM 4, AM 6, SSB 5) */
    int8_t  agc;           /* -1 = AUTO, 0..37 */
    uint8_t rfgain;        /* 0 = AUTO, 1..27 */
    uint8_t softmute;      /* FM 0..31, AM/SSB 0..63 */
    uint8_t avc;           /* 0..90 */
    uint8_t squelch_on;
    uint8_t squelch_type;  /* 0 = RSSI, 1 = SNR */
    uint8_t squelch_thr;   /* 0..100 */
    int16_t bfo;           /* -5000..5000 Hz */
    uint8_t hicut;         /* FM Hi-Cut 0..6 */
} state_mode_mem_t;

static inline int state_mode_slot_of(int radio_mode)
{
    return (radio_mode < 0 || radio_mode > 3) ? 0 : radio_mode;
}

/* Clamp every field into its legal range for the given slot. Returns true if
   the slot looked valid. */
static inline bool state_mode_mem_sanitize(state_mode_mem_t *m, int slot)
{
    if (!m) {
        return false;
    }
    int bwmax = (slot == 0) ? 4 : (slot == 1 ? 6 : 5);
    if (m->bw > bwmax) {
        m->bw = 0;
    }
    if (m->agc < -1 || m->agc > 37) {
        m->agc = -1;
    }
    if (m->rfgain > 27) {
        m->rfgain = 0;
    }
    if (slot == 0) {
        if (m->softmute > 31) {
            m->softmute = 16;
        }
    } else if (m->softmute > 63) {
        m->softmute = 4;
    }
    if (m->avc > 90) {
        m->avc = 60;
    }
    if (m->squelch_type > 1) {
        m->squelch_type = 0;
    }
    if (m->squelch_thr > 100) {
        m->squelch_thr = 4;
    }
    if (m->bfo > 5000) {
        m->bfo = 5000;
    }
    if (m->bfo < -5000) {
        m->bfo = -5000;
    }
    if (m->hicut > 6) {
        m->hicut = 0;
    }
    return m->valid != 0;
}

/* Decide which mode a band should adopt when entering it.
 *   band_fm    : band default is FM (broadcast band)  -> always FM
 *   band_ham   : ham/CB band (allows LSB/USB)
 *   mem_valid  : a remembered mode exists for this band
 *   mem_mode   : remembered mode
 *   prev_mode  : mode used on the previous band (used when nothing remembered)
 *   def_mode   : band's default_mode
 */
static inline int state_pick_mode(bool band_fm, bool band_ham, bool mem_valid,
                                  int mem_mode, int prev_mode, int def_mode)
{
    if (band_fm) {
        return 0;                       /* RADIO_MODE_FM */
    }
    if (mem_valid && mem_mode >= 1 && mem_mode <= 3) {
        if (mem_mode == 1) {
            return 1;                   /* AM allowed on any non-FM band */
        }
        if (band_ham) {
            return mem_mode;            /* LSB/USB only on ham/CB bands */
        }
        return 1;
    }
    if (prev_mode == 0) {
        return def_mode;                /* leaving FM -> band default */
    }
    if (!band_ham) {
        return 1;                       /* non-ham band -> AM */
    }
    return prev_mode;                   /* keep LSB/USB on ham bands */
}

/* ------------------------------------------------------------ QUICK mask */

#define STATE_QK_ITEMS 12
#define STATE_QK_ALL   ((uint16_t)((1u << STATE_QK_ITEMS) - 1u))

/* Old firmware stored the v1 4-item quick menu mask 0x000F as its default,
   and FoxClover 2.2.0-2.2.4 stored the previous "all items on" mask 0x07FF
   (11 items) as their default. Those legacy defaults (or 0) migrate to "all
   items on" so existing users also get the new 12th item (Seek). Any custom
   partial mask is kept as it is. */
static inline uint16_t state_quick_mask_migrate(uint16_t raw)
{
    uint16_t m = (uint16_t)(raw & STATE_QK_ALL);
    if (m == 0 || m == 0x000Fu || m == 0x07FFu) {
        return STATE_QK_ALL;
    }
    return m;
}

/* Effective mask: an empty mask falls back to all items (never lock out). */
static inline uint16_t state_quick_mask_effective(uint16_t mask)
{
    uint16_t m = (uint16_t)(mask & STATE_QK_ALL);
    return m ? m : STATE_QK_ALL;
}

/* Toggle one item in the mask. Refuses to turn off the last remaining item.
   Returns the new mask (unchanged when refused). */
static inline bool state_quick_mask_toggle(uint16_t *mask, int idx)
{
    if (!mask || idx < 0 || idx >= STATE_QK_ITEMS) {
        return false;
    }
    uint16_t m = state_quick_mask_effective(*mask);
    uint16_t bit = (uint16_t)(1u << idx);
    if (m & bit) {
        if ((m & (uint16_t)~bit) == 0) {
            *mask = m;
            return false;               /* last one: refuse */
        }
        m &= (uint16_t)~bit;
    } else {
        m |= bit;
    }
    *mask = m;
    return true;
}
