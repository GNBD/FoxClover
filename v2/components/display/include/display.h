/*
 * SPDX-FileCopyrightText: 2025 ESP32-SI4732 Radio
 * SPDX-FileCopyrightText: 2026 Max Arnold
 * SPDX-License-Identifier: MIT
 *
 * ST7789 LCD 드라이버 — LovyanGFX 백엔드 (8080 병렬 8비트).
 * ATS Mini 보드: WR/RD + D0~D7 + CS/DC/RST/BL.
 * 패널 자동 감지(RDDID): ST7789 원본/하이감마 + GC9307 미러패널.
 *
 * 깜빡임 방지: PSRAM 스프라이트에 그린 뒤 변경 영역(dirty rect)만 flush.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int pin_wr;
    int pin_rd;       /* 미사용 시 -1 */
    int pin_cs;
    int pin_dc;
    int pin_rst;
    int pin_bl;       /* 미사용 시 -1 */
    int pin_d[8];     /* D0~D7 */
    uint16_t width;   /* 논리 폭 (rotate_landscape면 가로 모드 폭) */
    uint16_t height;  /* 논리 높이 */
    bool rotate_landscape; /* true: setRotation(3) = MADCTL MV|MY (원본 0xA0) */
    uint16_t x_gap;   /* 미사용 */
    uint16_t y_gap;
    bool use_psram;   /* 스프라이트를 PSRAM에 할당 */
} display_config_t;

typedef enum {
    DISPLAY_FONT_TINY  = 0,   /* lgfx Font0 (GLCD 8px급) */
    DISPLAY_FONT_SMALL = 1,   /* lgfx Font2 (16px) */
    DISPLAY_FONT_LARGE = 2,   /* lgfx Font4 (32px) */
    DISPLAY_FONT_DIGIT = 3,   /* lgfx Font7 (7-seg 48px) */
    DISPLAY_FONT_HERO  = 4,   /* lgfx Font6 (48px 숫자 전용) */
    DISPLAY_FONT_TEXT48 = 5,  /* lgfx AsciiFont24x48 (24x48 영문) */
} display_font_t;

typedef enum {
    DISPLAY_DATUM_TL = 0,     /* 좌상단 */
    DISPLAY_DATUM_TC,         /* 상단 중앙 */
    DISPLAY_DATUM_TR,         /* 우상단 */
    DISPLAY_DATUM_ML,         /* 좌중앙 */
    DISPLAY_DATUM_MC,         /* 중앙 */
    DISPLAY_DATUM_MR,         /* 우중앙 */
    DISPLAY_DATUM_BL,         /* 좌하단 */
    DISPLAY_DATUM_BC,         /* 하단 중앙 */
    DISPLAY_DATUM_BR,         /* 우하단 */
} display_datum_t;

/** @brief 화면을 그릴 수 있는 유일한 태스크를 지정 (NULL = 현재 태스크) */
void display_set_owner_task(void *task);

/** @brief 소유 태스크 핸들 (초기화 전에는 NULL) */
void *display_owner_task(void);

/** @brief 지금 이 태스크가 화면을 그릴 수 있는가 */
bool display_owner_is_current(void);

/**
 * @brief 소유 태스크가 다른 태스크의 그리기 요청을 실제로 처리한다.
 * @return 처리한 명령 수
 */
int display_drain_deferred(void);

/** @brief 큐가 가득 차 버린 그리기 요청 수 */
uint32_t display_cmd_dropped(void);

/**
 * @brief FoxClover 2.2.5: 동기 flush 요청. 소유 태스크가 아닌 쪽에서 부르면
 *        DOP_FLUSH 를 단조 증가 시퀀스와 함께 큐에 넣고 그 시퀀스를 돌려준다.
 *        소유 태스크이면 바로 flush 하고 0(기다릴 필요 없음)을 돌려준다.
 */
uint32_t display_flush_request(void);

/** @brief display_flush_request() 가 돌려준 시퀀스의 flush 가 끝났는가 */
bool display_flush_done(uint32_t seq);

/** @brief flush 누계: 횟수, 전송 픽셀 수, 소요 시간(us) */
void display_stats(uint32_t *flushes, uint32_t *pixels, uint64_t *us);
void display_stats_reset(void);

/** @brief 텍스트 폭 캐시 적중/미스 */
void display_text_width_stats(uint32_t *hits, uint32_t *misses);

/** @brief 8080 병렬 버스 + 패널 초기화 (RDDID 자동 감지) */
esp_err_t display_init(const display_config_t *cfg);

/** @brief 스프라이트 사용 가능 여부 */
bool display_has_sprite(void);

/** @brief 화면 전체를 dirty로 표시 (다음 flush에서 전체 전송) */
void display_invalidate_all(void);

/** @brief 누적된 dirty 영역을 패널로 전송 */
esp_err_t display_flush(void);

/** @brief dirty 영역 수동 추가 */
void display_mark_dirty(int16_t x, int16_t y, uint16_t w, uint16_t h);

/** @brief 누적된 dirty 영역을 전송하지 않고 초기화 (애니메이션용) */
void display_clear_dirty(void);

/** @brief 전체 화면 채우기 (RGB565) */
esp_err_t display_fill_screen(uint16_t color_rgb565);

/** @brief 사각형 채우기 (화면 밖 클리핑) */
esp_err_t display_fill_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                            uint16_t color_rgb565);

/** @brief RGB565 버퍼를 그대로 블릿 (부팅 이미지 등) */
esp_err_t display_draw_rgb565(int16_t x, int16_t y, uint16_t w, uint16_t h,
                              const uint16_t *data);

/** @brief FoxClover 2.2.10: 1-bit sprite blit (MSB-first, rows padded to whole
 *  bytes: rowbytes = (w + 7) / 8). Bit 1 -> fg, bit 0 -> bg. One deferred
 *  display command when called from a non-owner task; data is copied into the
 *  PSRAM command buffer so the caller may free it immediately. */
esp_err_t display_draw_bitmap_1bpp(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                   const uint8_t *data, uint16_t fg,
                                   uint16_t bg);

/** @brief 4bpp alpha mask (rows padded to whole bytes), blended fg onto bg */
esp_err_t display_draw_aa_mask(int16_t x, int16_t y, uint16_t w, uint16_t h,
                               const uint8_t *mask, uint16_t fg, uint16_t bg);

/** @brief QR 코드를 지정한 배율/색상으로 그립니다. */
esp_err_t display_draw_qr(const char *text, int16_t x, int16_t y,
                          uint8_t scale, uint16_t fg_rgb565,
                          uint16_t bg_rgb565);

/** @brief 사각형 테두리 (1px) */
esp_err_t display_draw_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                            uint16_t color_rgb565);

/** @brief 직선 (1px) */
esp_err_t display_draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                            uint16_t color_rgb565);

/** @brief 클리핑 영역 설정/해제 */
esp_err_t display_set_clip(int16_t x, int16_t y, uint16_t w, uint16_t h);
void display_clear_clip(void);

/** @brief 라운드 사각형 채우기 */
esp_err_t display_fill_round_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                  uint16_t r, uint16_t color_rgb565);

/** @brief 라운드 사각형 테두리 (1px) */
esp_err_t display_draw_round_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                  uint16_t r, uint16_t color_rgb565);

/** @brief 원 채우기 (정수 좌표) */
esp_err_t display_fill_circle(int16_t cx, int16_t cy, uint16_t r,
                              uint16_t color_rgb565);

/** @brief 원 테두리 (1px, 정수 좌표) */
esp_err_t display_draw_circle(int16_t cx, int16_t cy, uint16_t r,
                              uint16_t color_rgb565);

/** @brief 원호 (0도 = 12시, 시계방향, r_in..r_out 두께) */
esp_err_t display_draw_arc(int16_t cx, int16_t cy, uint16_t r_out,
                           uint16_t r_in, uint16_t end_deg,
                           uint16_t color_rgb565);

/** @brief 스프라이트에서 픽셀 읽기 (RGB565, x/y/w/h 순) */
esp_err_t display_read_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                            uint16_t *out);

/**
 * @brief 스프라이트 원시 픽셀 버퍼 포인터 (swap565 단어, width*height 개).
 * 화면 전환 애니메이션이 스냅샷을 memcpy 로 합성할 때만 쓴다.
 * 스프라이트가 없거나 소유 태스크가 아니면 NULL.
 * 버퍼를 직접 바꾼 뒤에는 display_invalidate_all() + display_flush() 를 부른다.
 */
uint16_t *display_sprite_words(void);

/**
 * @brief 텍스트 출력 (불투명 bg, datum 기준 정렬)
 * @return 실제 그려진 폭(px)
 */
uint16_t display_draw_text(int16_t x, int16_t y, const char *text,
                           display_font_t font, uint16_t fg, uint16_t bg,
                           display_datum_t datum);

/** @brief FoxClover 2.2.10: alpha-only text (no background fill; alpha is
 *  blended over whatever pixels are already in the sprite). Used for text on
 *  top of the animated weather sky gradient. Owner task only. */
uint16_t display_draw_text_alpha(int16_t x, int16_t y, const char *text,
                                 display_font_t font, uint16_t fg,
                                 display_datum_t datum);

/** @brief 텍스트 폭(px) (현재 폰트 메트릭 기준) */
uint16_t display_text_width(const char *text, display_font_t font);

/** @brief 캐시를 쓰지 않는 텍스트 폭(px) — 다른 태스크(Lua mr.text_w)용 */
uint16_t display_text_width_raw(const char *text, display_font_t font);

/** @brief 사각형 안의 픽셀을 (dx,dy) 만큼 밀고 빈 곳을 fill 로 채운다 */
esp_err_t display_scroll_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                              int16_t dx, int16_t dy, uint16_t fill);

/** @brief 배율을 적용한 텍스트 출력 */
uint16_t display_draw_text_scaled(int16_t x, int16_t y, const char *text,
                                  display_font_t font, uint16_t fg, uint16_t bg,
                                  display_datum_t datum, uint8_t scale);
uint16_t display_draw_text_pct(int16_t x, int16_t y, const char *text,
                               display_font_t font, uint16_t fg, uint16_t bg,
                               display_datum_t datum, uint16_t pct);

/** @brief 배율을 적용한 텍스트 폭(px) */
uint16_t display_text_width_scaled(const char *text, display_font_t font,
                                   uint8_t scale);
uint16_t display_text_width_pct(const char *text, display_font_t font,
                                uint16_t pct);

/** @brief 폰트 높이(px) */
uint16_t display_font_height(display_font_t font);

/** @brief 백라이트 밝기 (0–100, LEDC PWM) */
esp_err_t display_set_backlight_level(uint8_t percent);

/** @brief 백라이트 on/off (100/0%) */
esp_err_t display_set_backlight(bool on);

esp_err_t display_capture_png(void **data, size_t *len);
void display_capture_free(void *data);

#define RGB565(r, g, b) \
    ((uint16_t)(((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))))

#ifdef __cplusplus
}
#endif
