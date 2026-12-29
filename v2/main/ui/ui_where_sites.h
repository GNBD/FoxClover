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
 *
 * FoxClover 2.2.0: rebuilt from the live eibi.txt (B26, 2026-12-20) and the
 * official EiBi README.TXT transmitter-site codes: the older table used
 * assumed two/three-letter codes (J "ty"/"na", KOR "hl", USA "fl", ...) that
 * did not match real EiBi site tokens. Korean "k" = Gimje (Kimjae) KBS World
 * Radio and all major broadcast sites below now match the live schedule.
 * Slash codes (/PHL-t, /OMA-a, ...) are relay sites (ITU of the host country).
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
    { "D",    "n",  52.6f,   12.9f, "Nauen" },
    { "D",    "wa",  52.7f,    9.8f, "Winsen" },
    { "D",    "mf",  50.0f,    9.0f, "Mainflingen" },
    { "D",    "r",  48.6f,   11.6f, "Rohrbach" },
    { "D",    "wh",  51.1f,   13.0f, "Waldheim" },
    { "D",    "pi",  53.7f,    9.8f, "Pinneberg" },
    { "G",    "w",  52.3f,   -2.7f, "Woofferton" },
    { "G",    "an",  54.9f,   -3.3f, "Anthorn" },
    { "F",    "i",  46.9f,    1.9f, "Issoudun" },
    { "E",    "n",  40.0f,   -3.4f, "Noblejas" },
    { "I",    "r",  41.8f,   12.5f, "Roma" },
    { "S",    "gr",  57.1f,   12.4f, "Varberg-Grimeton" },
    { "S",    "gs",  55.5f,   14.3f, "Gislövshammar" },
    { "DNK",  "hv",  55.6f,   12.5f, "Copenhagen Hvidovre" },
    { "FIN",  "v",  62.4f,   23.6f, "Virrat" },
    { "FIN",  "pk",  61.5f,   21.8f, "Pori" },
    { "HOL",  "n",  51.9f,    5.8f, "Nijmegen" },
    { "HNG",  "lh",  47.4f,   19.0f, "Lakihegy" },
    { "ROU",  "t",  44.8f,   26.1f, "Tiganesti 300kW" },
    { "ROU",  "g",  46.8f,   26.7f, "Galbeni" },
    { "GRC",  "o",  37.6f,   21.5f, "Olimpia" },
    { "GRC",  "i",  35.3f,   25.1f, "Iraklion" },
    { "RUS",  "t",  56.7f,   37.6f, "Taldom - Severnyj, Rad" },
    { "RUS",  "m",  55.8f,   37.3f, "Moscow/Moskva" },
    { "RUS",  "kh",  48.5f,  135.2f, "Khabarovsk" },
    { "RUS",  "rp",  47.3f,   39.7f, "Rostov-na-Donu" },
    { "TUR",  "e",  39.5f,   32.9f, "Emirler" },
    { "TUR",  "is",  41.0f,   28.8f, "Istanbul TAH" },
    { "IRN",  "s",  29.4f,   55.7f, "Sirjan" },
    { "IRN",  "ki",  37.4f,   50.0f, "Kiashar" },
    { "IRN",  "bb",  37.3f,   46.0f, "Bonab" },
    { "IRN",  "zb",  31.0f,   61.5f, "Zabol" },
    { "IRN",  "t",  34.7f,   60.8f, "Tayebad" },
    { "ALG",  "b",  31.6f,   -2.4f, "Béchar" },
    { "ALG",  "fk",  35.7f,    7.3f, "F'Kirina" },
    { "ALG",  "of",  36.7f,    3.0f, "Ouled Fayet" },
    { "ALG",  "r",  26.7f,    0.2f, "Reggane" },
    { "KOR",  "k",  35.8f,  126.8f, "Kimjae" },
    { "KOR",  "h",  37.2f,  126.8f, "Hwasung/Hwaseong" },
    { "KOR",  "d",  37.0f,  126.6f, "Dangjin" },
    { "KOR",  "t",  36.4f,  127.4f, "Taedok" },
    { "KRE",  "u",  40.1f,  126.1f, "Kujang" },
    { "KRE",  "k",  41.0f,  126.6f, "Kanggye" },
    { "KRE",  "c",  41.8f,  129.7f, "Chongjin" },
    { "KRE",  "p",  39.1f,  125.4f, "Pyongyang" },
    { "J",    "y",  36.2f,  139.8f, "Yamata" },
    { "J",    "c",  35.5f,  140.2f, "Chiba Nagara" },
    { "J",    "n",  43.3f,  145.6f, "Nemuro" },
    { "J",    "m",  35.1f,  139.6f, "Miura" },
    { "J",    "o",  37.4f,  140.8f, "Mount Otakadoya" },
    { "J",    "h",  33.5f,  130.2f, "Mount Hagane" },
    { "CHN",  "ka",  39.4f,   75.8f, "Kashi" },
    { "CHN",  "k",  24.9f,  102.5f, "Kunming-Anning CRI" },
    { "CHN",  "b",  39.8f,  116.8f, "Beijing-Matoucun" },
    { "CHN",  "x",  34.2f,  108.9f, "Xian-Xianyang" },
    { "CHN",  "t",  29.6f,   91.2f, "Tibet" },
    { "CHN",  "n",  22.8f,  108.2f, "Nanning" },
    { "CHN",  "B",  39.9f,  116.6f, "Beijing-Chaoyang/Gaobe" },
    { "CHN",  "u",  44.1f,   86.9f, "Urumqi" },
    { "CHN",  "uc",  44.0f,   87.2f, "Urumqi-Changji" },
    { "CHN",  "s",  38.2f,  114.1f, "Shijiazhuang" },
    { "CHN",  "d",  18.9f,  108.7f, "Dongfang" },
    { "CHN",  "L",  36.9f,  111.7f, "Lingshi" },
    { "CHN",  "j",  29.1f,  119.3f, "Jinhua" },
    { "CHN",  "a",  34.5f,  107.2f, "Baoji-Xinjie" },
    { "CHN",  "h",  40.8f,  111.8f, "Hohhot" },
    { "CHN",  "f",  26.1f,  119.4f, "Fuzhou" },
    { "CHN",  "q",  36.4f,   95.0f, "Ge'ermu/Golmud" },
    { "CHN",  "gx",  23.2f,  113.5f, "Guangzhou XSQ" },
    { "CHN",  "tj",  39.0f,  117.4f, "Tianjin" },
    { "CHN",  "as",  37.5f,  107.7f, "Baoji-Sifangshan" },
    { "CHN",  "sh",  31.6f,  121.7f, "Shanghai XSG Chongming" },
    { "CHN",  "hu",  44.2f,   86.9f, "Hutubi" },
    { "CHN",  "kl",  25.2f,  102.8f, "Kunming-Lantao PBS" },
    { "TWN",  "k",  23.5f,  120.2f, "Kouhu" },
    { "TWN",  "y",  25.0f,  121.1f, "Kuanyin" },
    { "TWN",  "p",  23.7f,  120.3f, "Paochung/Baujong PAO/B" },
    { "TWN",  "s",  25.2f,  121.4f, "Danshui/Tanshui/Tamsui" },
    { "TWN",  "m",  23.6f,  120.4f, "Minhsiung" },
    { "VTN",  "s",  21.2f,  105.4f, "Hanoi-Sontay" },
    { "VTN",  "vt",  10.4f,  107.1f, "Vung Tau" },
    { "VTN",  "dn",  16.1f,  108.2f, "Da Nang" },
    { "VTN",  "hp",  20.9f,  106.7f, "Hai Phong" },
    { "VTN",  "hu",  16.6f,  107.6f, "Hue" },
    { "THA",  "u",  17.4f,  102.8f, "Udon Thani" },
    { "THA",  "bv",  13.7f,  100.8f, "Bangkok Volmet" },
    { "PHL",  "b",  14.8f,  120.9f, "Bocaue" },
    { "PHL",  "i",  15.3f,  120.0f, "Iba" },
    { "PHL",  "t",  15.3f,  120.6f, "Tinang" },
    { "IND",  "b",  13.2f,   77.5f, "Bengaluru-Doddaballapu" },
    { "IND",  "d",  28.7f,   77.2f, "Delhi" },
    { "IND",  "j",  31.3f,   75.3f, "Jalandhar" },
    { "IND",  "ko",  23.0f,   88.3f, "Kolkata-Chinsurah" },
    { "AUS",  "ku", -15.8f,  128.7f, "Kununurra WA" },
    { "AUS",  "be", -36.6f,  144.2f, "Bendigo VIC" },
    { "NZL",  "r", -38.8f,  176.4f, "Rangitaiki" },
    { "INS",  "j",  -6.4f,  106.9f, "Jakarta" },
    { "MYA",  "p",  22.0f,   96.6f, "Phin Oo Lwin, Mandalay" },
    { "MYA",  "y",  16.9f,   96.2f, "Yegu" },
    { "CLN",  "p",   8.0f,   79.8f, "Puttalam" },
    { "KGZ",  "b",  42.9f,   75.0f, "Bishkek" },
    { "MLA",  "ka",   3.0f,  101.8f, "Kajang" },
    { "USA",  "o",  27.5f,  -80.9f, "Okeechobee, FL" },
    { "USA",  "g",  35.5f,  -77.2f, "Greenville, NC" },
    { "USA",  "q",  46.3f,  -67.8f, "Monticello, ME" },
    { "USA",  "n",  36.2f,  -86.9f, "Nashville, TN" },
    { "USA",  "L",  36.3f,  -86.1f, "Lebanon, TN" },
    { "ALS",  "ap",  59.7f, -151.7f, "Anchor Point" },
    { "MEX",  "e",  19.3f,  -99.0f, "Mexico City" },
    { "CUB",  "b",  22.9f,  -82.5f, "Bauta" },
    { "CUB",  "q",  22.8f,  -82.3f, "Quivicán/Titan" },
    { "B",    "b", -15.6f,  -48.1f, "Brasilia, Parque do Ro" },
    { "ARG",  "b", -34.6f,  -58.4f, "Buenos Aires" },
    { "EQA",  "c",  -0.2f,  -78.5f, "Pico Pichincha" },
    { "MDG",  "m", -15.7f,   46.4f, "Mahajanga" },
    { "USA",  "/PHL-t",  15.4f,  120.6f, "Tinang (VoA)" },
    { "USA",  "/GUM-a",  13.3f,  144.6f, "Agat, Guam" },
    { "USA",  "/KWT",  29.1f,   47.8f, "Kabd, Kuwait" },
    { "USA",  "/TJK",  37.5f,   68.7f, "Orzu, Tajikistan" },
    { "USA",  "/MDG", -15.7f,   46.4f, "Mahajanga" },
    { "USA",  "/UZB",  41.3f,   69.2f, "Tashkent" },
    { "USA",  "/THA-u",  17.4f,  102.8f, "Udon Thani" },
    { "USA",  "/HWA-m",  21.2f, -157.2f, "Moloka'i, Hawaii" },
    { "USA",  "/D-n",  52.6f,   12.9f, "Nauen, Germany" },
    { "USA",  "/D-L",  49.6f,    8.5f, "Lampertheim" },
    { "USA",  "/ARM",  40.2f,   44.5f, "Yerevan" },
    { "G",    "/OMA-a",  21.9f,   59.6f, "A'Seela, Oman" },
    { "G",    "/CYP",  34.6f,   33.0f, "Akrotiri, Cyprus" },
    { "G",    "/ASC",  -7.9f,  -14.4f, "Ascension Island" },
    { "G",    "/MDG", -15.7f,   46.4f, "Mahajanga" },
    { "G",    "/TJK",  37.5f,   68.7f, "Orzu, Tajikistan" },
    { "IND",  "/CLN-p",   8.0f,   79.8f, "Puttalam, Sri Lanka" },
    { "IND",  "/KGZ",  42.9f,   75.0f, "Bishkek, Kyrgyzstan" },
    { "CHN",  "/MLI",  12.7f,   -8.0f, "Bamako, Mali" },
    { "SWZ",  "/BEN-p",   9.3f,    2.6f, "Parakou, Benin" },
    { "CLA",  "/UZB",  41.3f,   69.2f, "Tashkent" },
    { "S",    "/UAE",  24.6f,   55.4f, "Al-Abjan, UAE" },
    { "CZE",  "/USA-o",  27.5f,  -80.9f, "Okeechobee, FL" },
    { "SVK",  "/USA-o",  27.5f,  -80.9f, "Okeechobee, FL" },
    { "CAN",  "/D-n",  52.6f,   12.9f, "Nauen, Germany" },
};
#define WHERE_SITE_COUNT ((int)(sizeof(WHERE_SITES) / sizeof(WHERE_SITES[0])))
