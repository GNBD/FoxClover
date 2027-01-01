/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 *
 * Custom layout runtime (prototype).
 *
 * NEWPROJECT (Modder Studio) writes main/ui_custom_layout.h, which defines
 * a list of uc_widget_t. When UI_CUSTOM_ENABLE is 1, the radio screen is
 * rendered from that list instead of the built-in layout.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>

#include "ui.h"
#include "ui_layout_fmt.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Widget model enums (uc_type_t, uc_color_t, uc_font_t, uc_align_t, UC_M_*,
   uc_bind_t) and the string tables shared with the /api/ui JSON converter
   live in ui_layout_fmt.h. */

typedef struct {
    uint8_t  type;      /* uc_type_t */
    uint8_t  fill;      /* uc_color_t (rect/bar) */
    uint8_t  stroke;    /* uc_color_t (rect) */
    uint8_t  color;     /* uc_color_t (text/bar) */
    uint8_t  font;      /* uc_font_t */
    uint8_t  align;     /* uc_align_t */
    uint8_t  bind;      /* uc_bind_t */
    uint8_t  chip;      /* text: draw chip background */
    uint8_t  modes;     /* UC_M_* (0 = all) */
    uint8_t  scale;     /* percent 50..200 (0 = 100) */
    int16_t  x, y, w, h;
    uint16_t max;
    const char *text;
    uint16_t uid;       /* 위젯 고유 번호 (Lua 이벤트 바인딩용, 0=없음) */
    const char *events; /* 이벤트 핸들러 목록: "click=w1_click,rotate=w1_rot" */
    void (*fn)(int x, int y, int w, int h);   /* UC_CUSTOM */
} uc_widget_t;

/** @brief 커스텀 레이아웃이 활성인지 (레이아웃 헤더의 UI_CUSTOM_ENABLE) */
bool ui_custom_active(void);

void ui_widget_override_text(uint16_t uid, const char *text);
void ui_widget_override_visible(uint16_t uid, bool visible);
void ui_widget_override_color(uint16_t uid, uint8_t color);
int  ui_widget_override_hidden(uint16_t uid);
const char *ui_widget_override_text_of(uint16_t uid);
int  ui_widget_override_color_of(uint16_t uid, int def);
int  ui_widget_bind_value(const uc_widget_t *w);

/** @brief 커스텀 레이아웃으로 라디오 화면 전체를 그린다. */
void ui_custom_render(const ui_state_t *s);
#ifdef __cplusplus
}
#endif
