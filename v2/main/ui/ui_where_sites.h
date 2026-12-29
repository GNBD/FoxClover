/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Compact offline lookup table: EiBi (ITU, transmitter site code) -> approximate
 * transmitter site latitude / longitude (degrees, +N / +E).
 *
 * Site codes come from the trailing token of the EiBi Remarks column
 * (eibi.txt v3 record field `site`). Coordinates are rounded to ~0.1 deg —
 * good for drawing a great-circle arc on a 320 px map, not for antenna work.
 * An unknown pair returns no coordinates (the Where? screen then shows
 * "no coordinates" rather than guessing).
 */
#pragma once

#include <stdint.h>

typedef struct {
    const char *itu;    /* ITU country code as in eibi.txt */
    const char *site;   /* site code (case-insensitive match) */
    float       lat;
    float       lon;
    const char *place;
} where_site_t;

static const where_site_t WHERE_SITES[] = {
    /* Europe */
    { "D",    "mf",  50.0f,   9.0f, "Mainflingen" },
    { "D",    "nf",  52.6f,  12.9f, "Nauen" },
    { "D",    "bi",  49.6f,   8.5f, "Biblis" },
    { "D",    "wa",  48.1f,  10.8f, "Wertachtal" },
    { "D",    "di",  49.3f,  11.4f, "Dillberg" },
    { "D",    "ho",  49.6f,   8.6f, "Hoechst" },
    { "G",    "wo",  52.3f,  -2.7f, "Woofferton" },
    { "G",    "sk",  54.7f,  -2.9f, "Skelton" },
    { "G",    "ra",  50.8f,  -2.6f, "Rampisham" },
    { "G",    "da",  52.3f,  -2.1f, "Droitwich" },
    { "G",    "as",  54.9f,  -3.2f, "Anthorn" },
    { "G",    "ru",  52.4f,  -1.3f, "Rugby" },
    { "F",    "is",  46.9f,   2.0f, "Issoudun" },
    { "F",    "al",  47.2f,   2.2f, "Allouis" },
    { "F",    "sa",  48.5f,   2.5f, "Saint-Assise" },
    { "E",    "no",  39.9f,  -3.5f, "Noblejas" },
    { "I",    "mi",  45.5f,   9.2f, "Milano" },
    { "I",    "rm",  41.9f,  12.5f, "Roma" },
    { "S",    "hb",  55.8f,  13.6f, "Hoerby" },
    { "S",    "sa",  60.6f,  16.5f, "Satra" },
    { "FIN",  "lo",  60.3f,  24.0f, "Lohja" },
    { "FIN",  "po",  61.5f,  21.6f, "Pori" },
    { "HNG",  "jo",  47.5f,  19.9f, "Jaszbereny" },
    { "HNG",  "bp",  47.5f,  19.0f, "Budapest" },
    { "ROU",  "ga",  46.7f,  27.0f, "Galbeni" },
    { "ROU",  "ti",  44.7f,  26.0f, "Tiganesti" },
    { "BUL",  "pl",  42.1f,  24.7f, "Plovdiv" },
    { "BUL",  "vl",  42.6f,  23.7f, "Vakarel" },
    { "NOR",  "sv",  59.6f,   5.3f, "Sveio" },
    { "DNK",  "ka",  55.7f,  11.1f, "Kalundborg" },
    { "HOL",  "lp",  51.9f,   5.0f, "Lopik" },
    { "BEL",  "wr",  50.7f,   4.6f, "Wavre" },
    { "POL",  "so",  51.2f,  23.0f, "Solec" },
    { "POL",  "wa",  52.2f,  21.0f, "Warszawa" },
    { "CZE",  "ri",  48.8f,  14.5f, "Rimov" },
    { "AUT",  "mo",  48.0f,  16.5f, "Moosbrunn" },
    { "SUI",  "sw",  46.8f,   7.3f, "Schwarzenburg" },
    { "GRC",  "av",  38.3f,  23.8f, "Avlis" },
    { "SRB",  "st",  44.5f,  20.2f, "Stubline" },
    { "IRL",  "cl",  53.4f,  -6.5f, "Clarkstown" },
    { "ISL",  "re",  64.1f, -21.9f, "Reykjavik" },
    { "POR",  "li",  38.7f,  -9.1f, "Lisboa" },
    { "MDA",  "ma",  47.0f,  28.9f, "Maiac" },

    /* Russia / CIS / Turkey / Middle East */
    { "RUS",  "ms",  55.8f,  37.6f, "Moscow" },
    { "RUS",  "sp",  59.9f,  30.3f, "St Petersburg" },
    { "RUS",  "nv",  55.0f,  82.9f, "Novosibirsk" },
    { "RUS",  "kr",  45.0f,  39.0f, "Krasnodar" },
    { "RUS",  "ir",  52.3f, 104.3f, "Irkutsk" },
    { "UKR",  "my",  46.9f,  31.9f, "Mykolaiv" },
    { "UKR",  "kh",  50.0f,  36.2f, "Kharkiv" },
    { "BLR",  "ms",  53.9f,  27.6f, "Minsk" },
    { "KAZ",  "ka",  49.8f,  73.1f, "Karaganda" },
    { "KAZ",  "al",  43.3f,  76.9f, "Almaty" },
    { "UZB",  "ta",  41.3f,  69.3f, "Tashkent" },
    { "TUR",  "em",  39.4f,  32.8f, "Emirler" },
    { "TUR",  "ca",  41.0f,  29.1f, "Camlıca" },
    { "CYP",  "li",  34.7f,  33.0f, "Limassol" },
    { "ISR",  "do",  32.5f,  34.9f, "Dor" },
    { "EGY",  "ab",  30.3f,  31.4f, "Abu Zaabal" },
    { "MAR",  "nb",  35.2f,  -2.9f, "Nador" },
    { "SAU",  "ri",  24.7f,  46.7f, "Riyadh" },
    { "IRN",  "si",  29.5f,  55.7f, "Sirjan" },
    { "IRN",  "za",  29.5f,  60.9f, "Zahedan" },

    /* Asia / Pacific */
    { "IND",  "al",  27.9f,  78.1f, "Aligarh" },
    { "IND",  "be",  13.0f,  77.6f, "Bengaluru" },
    { "IND",  "de",  28.6f,  77.2f, "Delhi" },
    { "PAK",  "is",  33.7f,  73.0f, "Islamabad" },
    { "CHN",  "b",   39.9f, 116.4f, "Beijing" },
    { "CHN",  "x",   34.3f, 108.9f, "Xi'an" },
    { "CHN",  "gui", 26.6f, 106.6f, "Guiyang" },
    { "CHN",  "k",   25.0f, 102.7f, "Kunming" },
    { "CHN",  "sh",  31.2f, 121.5f, "Shanghai" },
    { "CHN",  "ha",  45.8f, 126.5f, "Harbin" },
    { "CHN",  "ur",  43.8f,  87.6f, "Urumqi" },
    { "TWN",  "hu",  23.7f, 120.4f, "Huwei" },
    { "TWN",  "t",   25.0f, 121.5f, "Taipei" },
    { "TWN",  "k",   22.6f, 120.3f, "Kaohsiung" },
    { "J",    "ty",  34.6f, 135.7f, "Yamata" },
    { "J",    "na",  35.4f, 140.2f, "Nagara" },
    { "J",    "eb",  32.0f, 130.8f, "Ebino" },
    { "KOR",  "hl",  37.2f, 126.8f, "Hwaseong" },
    { "THA",  "ud",  17.4f, 102.8f, "Udon Thani" },
    { "THA",  "b",   13.7f, 100.5f, "Bangkok" },
    { "VTN",  "so",  21.1f, 105.5f, "Son Tay" },
    { "VTN",  "da",  16.0f, 108.2f, "Da Nang" },
    { "PHL",  "ti",  15.4f, 120.6f, "Tinang" },
    { "IDN",  "ck",  -6.3f, 107.2f, "Cikarang" },
    { "IDN",  "ja",  -6.2f, 106.8f, "Jakarta" },
    { "MYS",  "ka",   2.9f, 101.8f, "Kajang" },
    { "AUS",  "ku", -15.8f, 128.7f, "Kununurra" },
    { "AUS",  "br", -19.6f, 147.2f, "Brandon" },
    { "AUS",  "ba", -27.3f, 153.0f, "Bald Hills" },
    { "NZL",  "ra", -38.8f, 176.7f, "Rangitaiki" },

    /* Americas */
    { "USA",  "fl",  27.6f, -80.4f, "Vero Beach" },
    { "USA",  "ca",  38.4f,-121.8f, "Dixon" },
    { "USA",  "oh",  39.0f, -84.0f, "Bethany" },
    { "USA",  "tn",  36.1f, -86.8f, "Nashville" },
    { "USA",  "ak",  61.2f,-149.9f, "Anchorage" },
    { "USA",  "hi",  21.4f,-158.0f, "Hawaii" },
    { "CAN",  "sa",  45.8f, -64.3f, "Sackville" },
    { "CAN",  "al",  53.3f,-113.5f, "Edmonton" },
    { "MEX",  "me",  19.4f, -99.1f, "Mexico City" },
    { "BRA",  "br", -15.8f, -47.9f, "Brasilia" },
    { "BRA",  "sp", -23.5f, -46.6f, "Sao Paulo" },
    { "ARG",  "bu", -34.6f, -58.4f, "Buenos Aires" },
    { "CUB",  "be",  22.9f, -82.6f, "Bauta" },
};
#define WHERE_SITE_COUNT ((int)(sizeof(WHERE_SITES) / sizeof(WHERE_SITES[0])))
