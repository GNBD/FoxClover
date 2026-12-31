/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Compact const RODATA table: EiBi ITU country code -> short English country
 * name for the Where? bottom info bar ("RX Korea, Busan > TX Germany,
 * Mainflingen"). Covers every ITU code used in ui_where_sites.h; an unknown
 * code returns NULL and the caller falls back to "<ITU> <site>".
 * Const data lives in flash (RODATA): 0 B internal RAM.
 */
#pragma once

#include <stddef.h>
#include <strings.h>

typedef struct {
    const char *itu;
    const char *country;
} where_itu_t;

static const where_itu_t WHERE_ITU[] = {
    { "D",    "Germany" },
    { "G",    "UK" },
    { "F",    "France" },
    { "E",    "Spain" },
    { "I",    "Italy" },
    { "S",    "Sweden" },
    { "DNK",  "Denmark" },
    { "FIN",  "Finland" },
    { "HOL",  "Netherlands" },
    { "HNG",  "Hungary" },
    { "ROU",  "Romania" },
    { "GRC",  "Greece" },
    { "RUS",  "Russia" },
    { "TUR",  "Turkey" },
    { "IRN",  "Iran" },
    { "ALG",  "Algeria" },
    { "KOR",  "Korea" },
    { "KRE",  "North Korea" },
    { "J",    "Japan" },
    { "CHN",  "China" },
    { "TWN",  "Taiwan" },
    { "VTN",  "Vietnam" },
    { "THA",  "Thailand" },
    { "PHL",  "Philippines" },
    { "IND",  "India" },
    { "AUS",  "Australia" },
    { "NZL",  "New Zealand" },
    { "INS",  "Indonesia" },
    { "MYA",  "Myanmar" },
    { "CLN",  "Sri Lanka" },
    { "KGZ",  "Kyrgyzstan" },
    { "MLA",  "Malaysia" },
    { "USA",  "USA" },
    { "ALS",  "Alaska" },
    { "MEX",  "Mexico" },
    { "CUB",  "Cuba" },
    { "B",    "Brazil" },
    { "ARG",  "Argentina" },
    { "EQA",  "Ecuador" },
    { "MDG",  "Madagascar" },
    { "SWZ",  "Eswatini" },
    { "CLA",  "Clandestine" },
    { "CZE",  "Czechia" },
    { "SVK",  "Slovakia" },
    { "CAN",  "Canada" },
};
#define WHERE_ITU_COUNT ((int)(sizeof(WHERE_ITU) / sizeof(WHERE_ITU[0])))

/* Case-insensitive lookup; NULL when the code is not in the table. */
static inline const char *where_itu_country(const char *itu)
{
    if (!itu || !itu[0]) {
        return NULL;
    }
    for (int i = 0; i < WHERE_ITU_COUNT; ++i) {
        if (strcasecmp(WHERE_ITU[i].itu, itu) == 0) {
            return WHERE_ITU[i].country;
        }
    }
    return NULL;
}
