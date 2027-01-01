/*
 * SPDX-FileCopyrightText: 2025 ESP32-SI4732 Radio
 * SPDX-FileCopyrightText: 2026 Max Arnold
 * SPDX-License-Identifier: MIT
 *
 * ST7789 LCD 드라이버 — LovyanGFX 백엔드 (8080 병렬 8비트).
 * 패널/버스/시퀀스 클래스는 원본 ats-mini-recovery Display.h에서 포팅:
 *  - RDDID 자동 감지: ST7789 원본/하이감마, GC9307 미러패널 폴백
 *  - INIT_SEQUENCE_3 (TFT_eSPI JLX240) 시퀀스, MADCTL 회전 테이블
 *  - LCD_CAM OEN 핸드오프 픽스 (Bus_Parallel8_ATSMini)
 *
 * 깜빡임 방지:
 *  - PSRAM 스프라이트(320x170 RGB565)에 모든 그리기를 수행
 *  - 변경 영역(dirty rect)만 패널로 flush
 *  - PSRAM 없으면 직접 렌더링(부분 영역 클리어로 최소화)
 * 백라이트는 LEDC PWM (0–100%, 20kHz).
 */
#include <LovyanGFX.hpp>
#include <esp_rom_gpio.h>
#include <hal/gpio_ll.h>
#include <string.h>
#include <stdlib.h>

#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <assert.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_heap_caps.h"

#include "display.h"
#include "krfont.h"
#include "aafont.h"
#include "scroll_rect_math.h"
#include "lgfx/utility/lgfx_qrcode.h"

static const char *TAG = "display";

#define LCD_FREQ_WRITE_HZ  20000000   /* 원본 freq_write=20MHz */
#define LCD_PANEL_WIDTH    170        /* 세로 패널 원본 폭 */
#define LCD_PANEL_OFFSET_X 35         /* 원본 offset_x=35 */

#define LCD_ID_ORIGINAL    0x8181B3u
#define LCD_ID_HIGH_GAMMA  0x858552u
#define LCD_ID_MIRRORED    0x009307u
#define LCD_CMD_RDDID      0x04

/* --------------------------------------------------------------------------
 * 원본 Display.h 클래스 포팅 (버스 OEN 픽스 / INIT_SEQUENCE_3 / GC9307)
 * ------------------------------------------------------------------------ */

class Bus_Parallel8_ATSMini : public lgfx::Bus_Parallel8
{
  bool initialized = false;

public:
  using lgfx::Bus_Parallel8::beginRead;

  bool init(void) override
  {
    if (!initialized) initialized = lgfx::Bus_Parallel8::init();
    return initialized;
  }

  void release(void) override
  {
    if (!initialized) return;
    lgfx::Bus_Parallel8::release();
    initialized = false;
  }

  void beginRead(void) override
  {
    wait();
    const auto& cfg = config();
    for (int8_t pin : cfg.pin_data)
    {
      gpio_ll_set_output_enable_ctrl(&GPIO, pin, false, false);
      gpio_ll_output_disable(&GPIO, pin);
    }

    gpio_ll_set_level(&GPIO, cfg.pin_rs, 1);
    esp_rom_gpio_connect_out_signal(cfg.pin_rs, SIG_GPIO_OUT_IDX, false, false);
    gpio_ll_set_level(&GPIO, cfg.pin_rd, 0);
  }
};

class Panel_ST7789_ATSMini : public lgfx::Panel_ST7789
{
public:
  bool highGammaDisplay = false;

  Panel_ST7789_ATSMini()
  {
    _nop_closing = false; /* 전용 CS 핀 보드 */
  }

protected:
  uint8_t getMadCtl(uint8_t rotation) const override
  {
    static constexpr uint8_t values[] =
    {
      0,
      MAD_MX | MAD_MV,
      MAD_MX | MAD_MY,
      MAD_MV | MAD_MY,
    };
    return values[rotation & 3];
  }

  const uint8_t* getInitCommands(uint8_t listno) const override
  {
    static constexpr uint8_t list0[] =
    {
      CMD_SLPOUT   , CMD_INIT_DELAY, 120,
      CMD_NORON    , 0,
      CMD_PORCTRL  , 5, 0x0B, 0x0B, 0x00, 0x33, 0x33,
      CMD_GCTRL    , 1, 0x75,
      CMD_VCOMS    , 1, 0x28,
      CMD_LCMCTRL  , 1, 0x2C,
      CMD_VDVVRHEN , 1, 0x01,
      CMD_VRHS     , 1, 0x1F,
      CMD_FRCTR2   , 1, 0x13,
      CMD_PWCTRL1  , 1, 0xA7,
      CMD_PWCTRL1  , 2, 0xA4, 0xA1,
      0xD6         , 1, 0xA1,
      CMD_PVGAMCTRL, 14, 0xF0, 0x05, 0x0A, 0x06, 0x06, 0x03, 0x2B,
                       0x32, 0x43, 0x36, 0x11, 0x10, 0x2B, 0x32,
      CMD_NVGAMCTRL, 14, 0xF0, 0x08, 0x0C, 0x0B, 0x09, 0x24, 0x2B,
                       0x22, 0x43, 0x38, 0x15, 0x16, 0x2F, 0x37,
      CMD_DISPON   , CMD_INIT_DELAY, 120,
      0xFF, 0xFF,
    };
    static constexpr uint8_t highGamma[] =
    {
      0x26, 1, 0x08, /* GAMSET: Gamma Curve 3 */
      0x55, 1, 0xB1, /* WRCACE: High enhancement, UI mode */
      0xFF, 0xFF,
    };
    if (listno == 0) return list0;
    if (listno == 1 && highGammaDisplay) return highGamma;
    return nullptr;
  }
};

class Panel_GC9307_ATSMini : public lgfx::Panel_GC9307
{
public:
  void setWindow(uint_fast16_t xs, uint_fast16_t ys,
                 uint_fast16_t xe, uint_fast16_t ye) override
  {
    /* Panel_GC9307의 하드코딩 34px 대신 설정된 offset 사용 */
    lgfx::Panel_GC9xxx::setWindow(xs, ys, xe, ye);
  }
};

class MiniLgfx : public lgfx::LGFX_Device
{
  uint32_t displayId = 0;
  Panel_ST7789_ATSMini displayPanel;
  Panel_GC9307_ATSMini gc9307Panel;
  Bus_Parallel8_ATSMini bus;

public:
  void configure(const display_config_t *cfg)
  {
    {
      auto c = bus.config();
      c.freq_write = LCD_FREQ_WRITE_HZ;
      c.pin_wr = cfg->pin_wr;
      c.pin_rd = cfg->pin_rd;
      c.pin_rs = cfg->pin_dc;
      c.pin_d0 = cfg->pin_d[0];
      c.pin_d1 = cfg->pin_d[1];
      c.pin_d2 = cfg->pin_d[2];
      c.pin_d3 = cfg->pin_d[3];
      c.pin_d4 = cfg->pin_d[4];
      c.pin_d5 = cfg->pin_d[5];
      c.pin_d6 = cfg->pin_d[6];
      c.pin_d7 = cfg->pin_d[7];
      bus.config(c);
      displayPanel.setBus(&bus);
    }
    {
      auto c = displayPanel.config();
      c.pin_cs = cfg->pin_cs;
      c.pin_rst = cfg->pin_rst;
      c.rgb_order = true;          /* LCMCTRL=0x2C(XBGR=1) → MADCTL RGB */
      c.panel_width = LCD_PANEL_WIDTH;
      c.offset_x = LCD_PANEL_OFFSET_X;
      c.dummy_read_pixel = 8;
      c.invert = true;
      c.bus_shared = false;
      displayPanel.config(c);

      auto g = gc9307Panel.config();
      g.pin_cs = c.pin_cs;
      g.pin_rst = c.pin_rst;
      g.panel_width = LCD_PANEL_WIDTH;
      g.offset_x = LCD_PANEL_OFFSET_X;
      g.bus_shared = false;
      gc9307Panel.config(g);
      gc9307Panel.setBus(&bus);
    }
    setPanel(&displayPanel);
  }

protected:
  bool init_impl(bool use_reset, bool use_clear) override
  {
    /* RDDID 읽기 전용으로 패널 초기화 테이블 없이 버스/리셋만 준비 */
    if (!displayPanel.lgfx::Panel_Device::init(use_reset)) return false;
    displayId = displayPanel.isReadable()
        ? __builtin_bswap32(displayPanel.readCommand(LCD_CMD_RDDID, 0, 3)) >> 8
        : 0;
    displayPanel.highGammaDisplay = displayId == LCD_ID_HIGH_GAMMA;
    if (displayId == LCD_ID_MIRRORED) {
      setPanel(&gc9307Panel);
    } else {
      setPanel(&displayPanel);
    }
    return lgfx::LGFX_Device::init_impl(false, use_clear);
  }

public:
  uint32_t getDisplayId() const { return displayId; }
};

/* --------------------------------------------------------------------------
 * 백라이트 (LEDC PWM, GPIO 폴백)
 * ------------------------------------------------------------------------ */

#define BL_LEDC_MODE     LEDC_LOW_SPEED_MODE
#define BL_LEDC_TIMER    LEDC_TIMER_0
#define BL_LEDC_CHANNEL  LEDC_CHANNEL_0
#define BL_LEDC_FREQ_HZ  20000   /* 가시 플리커 제거 */

static int       s_bl = -1;
static bool      s_bl_pwm;
static MiniLgfx  s_tft;
static bool      s_inited;

/* 스프라이트 (PSRAM) + dirty rect */
static lgfx::LGFX_Sprite *s_sprite;
static bool      s_use_sprite;
static int16_t   s_dx0, s_dy0, s_dx1, s_dy1;   /* [x0, x1) [y0, y1) */
static int16_t   s_w, s_h;
/* clip rectangle for direct sprite writes (mirrors canvas()->setClipRect) */
static int16_t   s_clip_l = 0, s_clip_t = 0, s_clip_r = 0, s_clip_b = 0;
static uint16_t *s_pixbuf = nullptr;   /* sprite pixel buffer fast path */
/* 2.2.10: alpha-only text mode (display_draw_text_alpha) */
static bool      s_text_alpha_only = false;

/* --------------------------------------------------------------------------
 * 소유 태스크 + 지연 그리기 큐
 *
 * 화면은 한 태스크만 만진다. 초기화한 태스크(메인 루프)가 소유자이고,
 * 다른 태스크(BLE 호스트·httpd·콘솔·애드온)가 그리기 API 를 부르면
 * 픽셀을 건드리지 않고 명령만 큐에 넣는다. 소유 태스크가 메인 루프에서
 * display_drain_deferred() 로 큐를 비우며 실제로 그린다.
 * ------------------------------------------------------------------------ */

typedef enum {
    DOP_NONE = 0,
    DOP_FILL_SCREEN,
    DOP_FILL_RECT,
    DOP_DRAW_RECT,
    DOP_FILL_ROUND_RECT,
    DOP_DRAW_ROUND_RECT,
    DOP_FILL_CIRCLE,
    DOP_DRAW_CIRCLE,
    DOP_LINE,
    DOP_ARC,
    DOP_TEXT,
    DOP_TEXT_PCT,
    DOP_TEXT_SCALED,
    DOP_INVALIDATE_ALL,
    DOP_FLUSH,
    DOP_SET_CLIP,
    DOP_CLEAR_CLIP,
    DOP_SCROLL_RECT,
    DOP_BITMAP,
} display_op_t;

typedef struct {
    uint8_t  op;
    uint8_t  font;
    uint8_t  datum;
    uint8_t  reserved;
    int16_t  x;
    int16_t  y;
    uint16_t w;
    uint16_t h;
    uint16_t c1;
    uint16_t c2;
    uint16_t aux;
    uint16_t toff;
    uint16_t tlen;
    uint32_t seq;       /* 2.2.5: DOP_FLUSH sync tag (0 = async) */
} display_cmd_t;

/* FoxClover 2.2.5: 512 -> 2048 cmds, 8192 -> 16384 chars (both PSRAM only). */
#define DISPLAY_CMD_MAX   2048
#define DISPLAY_TEXT_MAX  16384
/* 2.2.10: 1-bit bitmap bytes queued for mr.bitmap() (PSRAM only). */
#define DISPLAY_BMP_MAX   16384

static TaskHandle_t       s_owner;
static SemaphoreHandle_t  s_cmd_mtx;
/* 2.2.2: the deferred draw queue and text buffer live in PSRAM (allocated on
   demand, internal malloc fallback only if PSRAM is unavailable). They are
   touched only from task context under s_cmd_mtx / by the owner task, never
   from an ISR or a flash-cache-disabled path. */
static display_cmd_t     *s_cmd;
static int                s_cmd_head, s_cmd_tail;
static char              *s_text;
static uint16_t           s_text_len;
static uint8_t           *s_bmp;
static uint16_t           s_bmp_len;
static bool               s_in_drain;
static uint32_t           s_cmd_dropped;
/* 2.2.5: sync flush sequence (DOP_FLUSH with seq > 0). The owner task stores
   the seq of the last executed tagged flush here; display_flush_done() checks
   it with a signed difference so wrap-around stays correct. */
static uint32_t           s_flush_req_seq;
static volatile uint32_t  s_flush_done_seq;

/* 프레임 계측 (flush 단위) */
static uint32_t s_flush_count;
static uint32_t s_flush_pixels;
static uint64_t s_flush_us;
static uint16_t *s_shadow;   /* 마지막으로 패널에 보낸 화면 (부분 갱신 판정용) */

static esp_err_t backlight_level(uint8_t percent);

bool display_owner_is_current(void)
{
    /* Only the task that owns the display may touch the sprite/panel.
       s_in_drain must NOT make other tasks look like the owner: during a
       deferred drain the httpd/BLE/console task would then draw directly
       into the same PSRAM sprite and corrupt the frame. */
    return s_owner == NULL ||
           xTaskGetCurrentTaskHandle() == s_owner;
}

void display_set_owner_task(void *task)
{
    s_owner = task ? (TaskHandle_t)task : xTaskGetCurrentTaskHandle();
}

void *display_owner_task(void)
{
    return (void *)s_owner;
}

/* 큐가 가득 차면 그리기를 건너뛰고 횟수만 센다. */
static void defer_op(uint8_t op, int16_t x, int16_t y, uint16_t w, uint16_t h,
                     uint16_t c1, uint16_t c2, uint8_t font, uint8_t datum,
                     uint16_t aux, const char *text)
{
    if (!s_cmd_mtx || !s_cmd || !s_text) {
        return;
    }
#if defined(CONFIG_COMPILER_OPTIMIZATION_DEBUG)
    /* 디버그 빌드: 소유 태스크 밖에서 그리기를 시도하면 바로 멈춘다 */
    assert(false && "display drawn from a non-owner task");
#endif
    xSemaphoreTake(s_cmd_mtx, portMAX_DELAY);
    if (s_cmd_head - s_cmd_tail >= DISPLAY_CMD_MAX) {
        ++s_cmd_dropped;
        xSemaphoreGive(s_cmd_mtx);
        return;
    }
    display_cmd_t *d = &s_cmd[s_cmd_head % DISPLAY_CMD_MAX];
    memset(d, 0, sizeof(*d));
    d->op = op;
    d->font = font;
    d->datum = datum;
    d->aux = aux;
    d->x = x;
    d->y = y;
    d->w = w;
    d->h = h;
    d->c1 = c1;
    d->c2 = c2;
    d->aux = aux;
    if (text && *text) {
        size_t n = strlen(text);
        if (n > 511) {
            n = 511;
        }
        if ((size_t)s_text_len + n + 1 <= DISPLAY_TEXT_MAX) {
            memcpy(&s_text[s_text_len], text, n);
            s_text[s_text_len + n] = '\0';
            d->toff = s_text_len;
            d->tlen = (uint16_t)(n + 1);
            s_text_len = (uint16_t)(s_text_len + n + 1);
        }
    }
    ++s_cmd_head;
    xSemaphoreGive(s_cmd_mtx);
}

int display_drain_deferred(void)
{
    int n = 0;
    if (!s_cmd_mtx || !s_cmd || !s_text || !display_owner_is_current()) {
        return 0;
    }
    while (1) {
        display_cmd_t c;
        xSemaphoreTake(s_cmd_mtx, portMAX_DELAY);
        if (s_cmd_tail >= s_cmd_head) {
            /* 큐가 비면 문자열 버퍼도 되감는다 */
            s_text_len = 0;
            s_bmp_len = 0;
            s_cmd_tail = 0;
            s_cmd_head = 0;
            xSemaphoreGive(s_cmd_mtx);
            break;
        }
        c = s_cmd[s_cmd_tail % DISPLAY_CMD_MAX];
        ++s_cmd_tail;
        /* 텍스트는 잠금을 잡은 채 로컬 버퍼로 복사한다: 다른 태스크가 같은
           s_text 에 붙이는 중이거나(큐가 비워지며 되감길 때) 포인터가
           바뀌는 경합을 막는다. */
        char tbuf[512];
        tbuf[0] = '\0';
        if (c.tlen && (size_t)c.toff + (size_t)c.tlen <= DISPLAY_TEXT_MAX) {
            size_t n = c.tlen - 1;
            if (n >= sizeof(tbuf)) {
                n = sizeof(tbuf) - 1;
            }
            memcpy(tbuf, &s_text[c.toff], n);
            tbuf[n] = '\0';
        }
        xSemaphoreGive(s_cmd_mtx);

        const char *text = c.tlen ? tbuf : NULL;
        s_in_drain = true;
        switch (c.op) {
        case DOP_FILL_SCREEN:      display_fill_screen(c.c1); break;
        case DOP_FILL_RECT:        display_fill_rect(c.x, c.y, c.w, c.h, c.c1); break;
        case DOP_DRAW_RECT:        display_draw_rect(c.x, c.y, c.w, c.h, c.c1); break;
        case DOP_FILL_ROUND_RECT:  display_fill_round_rect(c.x, c.y, c.w, c.h, c.aux, c.c1); break;
        case DOP_DRAW_ROUND_RECT:  display_draw_round_rect(c.x, c.y, c.w, c.h, c.aux, c.c1); break;
        case DOP_FILL_CIRCLE:      display_fill_circle(c.x, c.y, c.w, c.c1); break;
        case DOP_DRAW_CIRCLE:      display_draw_circle(c.x, c.y, c.w, c.c1); break;
        case DOP_LINE:             display_draw_line(c.x, c.y, (int16_t)c.w, (int16_t)c.h, c.c1); break;
        case DOP_ARC:              display_draw_arc(c.x, c.y, c.w, c.h, c.aux, c.c1); break;
        case DOP_TEXT:
            if (text) display_draw_text(c.x, c.y, text, (display_font_t)c.font,
                                        c.c1, c.c2, (display_datum_t)c.datum);
            break;
        case DOP_TEXT_PCT:
            if (text) display_draw_text_pct(c.x, c.y, text,
                                            (display_font_t)c.font, c.c1, c.c2,
                                            (display_datum_t)c.datum, c.aux);
            break;
        case DOP_TEXT_SCALED:
            if (text) display_draw_text_scaled(c.x, c.y, text,
                                               (display_font_t)c.font, c.c1, c.c2,
                                               (display_datum_t)c.datum, c.aux);
            break;
        case DOP_INVALIDATE_ALL:   display_invalidate_all(); break;
        case DOP_SET_CLIP:         display_set_clip(c.x, c.y, c.w, c.h); break;
        case DOP_CLEAR_CLIP:       display_clear_clip(); break;
        case DOP_SCROLL_RECT:
            display_scroll_rect(c.x, c.y, c.w, c.h, (int16_t)c.c2,
                                (int16_t)c.aux, c.c1);
            break;
        case DOP_BITMAP:
            if (s_bmp && (size_t)c.toff + (size_t)c.tlen <= DISPLAY_BMP_MAX) {
                display_draw_bitmap_1bpp(c.x, c.y, c.w, c.h,
                                         &s_bmp[c.toff], c.c1, c.c2);
            }
            break;
        case DOP_FLUSH:
            display_flush();
            if (c.seq > 0) {
                s_flush_done_seq = c.seq;
            }
            break;
        default: break;
        }
        s_in_drain = false;
        ++n;
    }
    return n;
}

uint32_t display_cmd_dropped(void)
{
    return s_cmd_dropped;
}

/* 2.2.5: tag a DOP_FLUSH with a monotonic sequence number so a non-owner
   task (Lua mr.flush(true)) can wait until the owner really flushed.
   Returns 0 when nothing has to be waited for (owner task: flushed directly;
   queue unavailable: nothing to wait for). Returns 1 on a full queue (never
   completes, so the caller's timeout reports false). */
uint32_t display_flush_request(void)
{
    if (!s_inited) {
        return 0;
    }
    if (display_owner_is_current()) {
        display_flush();
        return 0;
    }
    if (!s_cmd_mtx || !s_cmd || !s_text) {
        return 0;
    }
    xSemaphoreTake(s_cmd_mtx, portMAX_DELAY);
    if (s_cmd_head - s_cmd_tail >= DISPLAY_CMD_MAX) {
        ++s_cmd_dropped;
        xSemaphoreGive(s_cmd_mtx);
        return 1;               /* dropped: caller times out -> false */
    }
    display_cmd_t *d = &s_cmd[s_cmd_head % DISPLAY_CMD_MAX];
    memset(d, 0, sizeof(*d));
    d->op = DOP_FLUSH;
    d->seq = ++s_flush_req_seq;
    if (d->seq == 0) {
        d->seq = ++s_flush_req_seq;
    }
    uint32_t seq = d->seq;
    ++s_cmd_head;
    xSemaphoreGive(s_cmd_mtx);
    return seq;
}

bool display_flush_done(uint32_t seq)
{
    if (seq == 0) {
        return true;
    }
    return (int32_t)(s_flush_done_seq - seq) >= 0;
}

void display_stats(uint32_t *flushes, uint32_t *pixels, uint64_t *us)
{
    if (flushes) *flushes = s_flush_count;
    if (pixels)  *pixels  = s_flush_pixels;
    if (us)      *us      = s_flush_us;
}

void display_stats_reset(void)
{
    s_flush_count = 0;
    s_flush_pixels = 0;
    s_flush_us = 0;
}

static esp_err_t backlight_init(int pin, uint8_t percent)
{
    s_bl = pin;
    if (pin < 0) {
        return ESP_OK;
    }
    ledc_timer_config_t tcfg = {};
    tcfg.speed_mode = BL_LEDC_MODE;
    tcfg.duty_resolution = LEDC_TIMER_8_BIT;
    tcfg.timer_num = BL_LEDC_TIMER;
    tcfg.freq_hz = BL_LEDC_FREQ_HZ;
    tcfg.clk_cfg = LEDC_AUTO_CLK;
    esp_err_t err = ledc_timer_config(&tcfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ledc timer failed (%s), GPIO fallback", esp_err_to_name(err));
        gpio_config_t io = {};
        io.pin_bit_mask = 1ULL << pin;
        io.mode = GPIO_MODE_OUTPUT;
        ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "bl gpio");
        gpio_set_level((gpio_num_t)pin, percent ? 1 : 0);
        s_bl_pwm = false;
        return ESP_OK;
    }
    ledc_channel_config_t ccfg = {};
    ccfg.gpio_num = pin;
    ccfg.speed_mode = BL_LEDC_MODE;
    ccfg.channel = BL_LEDC_CHANNEL;
    ccfg.timer_sel = BL_LEDC_TIMER;
    ccfg.duty = 0;
    ccfg.hpoint = 0;
    ESP_RETURN_ON_ERROR(ledc_channel_config(&ccfg), TAG, "bl channel");
    s_bl_pwm = true;
    return backlight_level(percent);
}

static esp_err_t backlight_level(uint8_t percent)
{
    ESP_RETURN_ON_FALSE(s_bl >= 0, ESP_ERR_NOT_SUPPORTED, TAG, "no bl pin");
    if (percent > 100) {
        percent = 100;
    }
    if (s_bl_pwm) {
        uint32_t duty = (uint32_t)percent * 255 / 100;
        ESP_RETURN_ON_ERROR(ledc_set_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL, duty),
                            TAG, "set duty");
        return ledc_update_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL);
    }
    gpio_set_level((gpio_num_t)s_bl, percent ? 1 : 0);
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * dirty rect + 스프라이트
 * ------------------------------------------------------------------------ */

static void dirty_reset(void)
{
    s_dx0 = s_w;  s_dy0 = s_h;
    s_dx1 = 0;    s_dy1 = 0;
}

void display_mark_dirty(int16_t x, int16_t y, uint16_t w, uint16_t h)
{
    if (w == 0 || h == 0) {
        return;
    }
    if (!display_owner_is_current()) {
        return;
    }
    int32_t x0 = x, y0 = y;
    int32_t x1 = (int32_t)x + w, y1 = (int32_t)y + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s_w) x1 = s_w;
    if (y1 > s_h) y1 = s_h;
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    if (x0 < s_dx0) s_dx0 = (int16_t)x0;
    if (y0 < s_dy0) s_dy0 = (int16_t)y0;
    if (x1 > s_dx1) s_dx1 = (int16_t)x1;
    if (y1 > s_dy1) s_dy1 = (int16_t)y1;
}

void display_invalidate_all(void)
{
    if (!display_owner_is_current()) {
        defer_op(DOP_INVALIDATE_ALL, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
        return;
    }
    display_mark_dirty(0, 0, (uint16_t)s_w, (uint16_t)s_h);
}

void display_clear_dirty(void)
{
    dirty_reset();
}

/* 그리기 대상: 스프라이트 또는 패널 */
static inline lgfx::LovyanGFX *canvas(void)
{
    return s_use_sprite ? (lgfx::LovyanGFX *)s_sprite : (lgfx::LovyanGFX *)&s_tft;
}

esp_err_t display_flush(void)
{
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!display_owner_is_current()) {
        /* 다른 태스크는 직접 전송하지 않고 소유 태스크에 요청만 남긴다 */
        defer_op(DOP_FLUSH, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
        return ESP_OK;
    }
    if (s_dx1 <= s_dx0 || s_dy1 <= s_dy0) {
        return ESP_OK;
    }
    if (!s_use_sprite) {
        dirty_reset();
        return ESP_OK;
    }
    int32_t x = s_dx0, y = s_dy0;
    int32_t w = s_dx1 - s_dx0, h = s_dy1 - s_dy0;
    int64_t t0 = esp_timer_get_time();
    /* 스프라이트 버퍼에서 dirty 영역만 pushImage */
    const uint16_t *buf = (const uint16_t *)s_sprite->getBuffer();
    if (buf) {
        int32_t stride = s_sprite->width();
        int32_t sx = x, sy = y, sw = w, sh = h;

        /* 안정성 우선: dirty 영역을 그대로 전송한다.
           (픽셀 단위 부분 최적화는 빠른 갱신에서 잔상/깨짐을 유발했다.) */

        s_tft.startWrite();
        s_tft.setAddrWindow(sx, sy, sw, sh);
        for (int32_t row = 0; row < sh; ++row) {
            s_tft.writePixels(&buf[(sy + row) * stride + sx], sw);
        }
        s_tft.endWrite();

        s_flush_us += (uint64_t)(esp_timer_get_time() - t0);
        s_flush_pixels += (uint32_t)(sw * sh);
        ++s_flush_count;
    }
    dirty_reset();
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * C API
 * ------------------------------------------------------------------------ */

esp_err_t display_init(const display_config_t *cfg)
{
    ESP_RETURN_ON_FALSE(cfg && cfg->width && cfg->height, ESP_ERR_INVALID_ARG,
                        TAG, "bad cfg");

    s_w = (int16_t)cfg->width;
    s_h = (int16_t)cfg->height;
    dirty_reset();
    if (!s_cmd_mtx) {
        s_cmd_mtx = xSemaphoreCreateMutex();
    }
    if (!s_cmd) {
        s_cmd = (display_cmd_t *)heap_caps_malloc(
            sizeof(display_cmd_t) * DISPLAY_CMD_MAX,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_cmd) {
            ESP_LOGW(TAG, "cmd queue PSRAM alloc failed, internal fallback");
            s_cmd = (display_cmd_t *)malloc(sizeof(display_cmd_t) * DISPLAY_CMD_MAX);
        }
    }
    if (!s_text) {
        s_text = (char *)heap_caps_malloc(DISPLAY_TEXT_MAX,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_text) {
            ESP_LOGW(TAG, "text buffer PSRAM alloc failed, internal fallback");
            s_text = (char *)malloc(DISPLAY_TEXT_MAX);
        }
    }
    if (!s_bmp) {
        s_bmp = (uint8_t *)heap_caps_malloc(DISPLAY_BMP_MAX,
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_bmp) {
            ESP_LOGW(TAG, "bmp buffer PSRAM alloc failed, internal fallback");
            s_bmp = (uint8_t *)malloc(DISPLAY_BMP_MAX);
        }
    }
    ESP_LOGI(TAG, "deferred queue %d cmds / %d chars (%s)", DISPLAY_CMD_MAX,
             DISPLAY_TEXT_MAX, (s_cmd && s_text) ? "ok" : "alloc failed");
    if (s_owner == NULL) {
        s_owner = xTaskGetCurrentTaskHandle();
    }

    s_tft.configure(cfg);
    if (!s_tft.init()) {
        ESP_LOGE(TAG, "LovyanGFX init failed");
        return ESP_FAIL;
    }
    if (cfg->rotate_landscape) {
        s_tft.setRotation(3);
    }

    uint32_t id = s_tft.getDisplayId();
    const char *kind = "unknown";
    if (id == LCD_ID_ORIGINAL)        kind = "ST7789 original";
    else if (id == LCD_ID_HIGH_GAMMA) kind = "ST7789 high-gamma";
    else if (id == LCD_ID_MIRRORED)   kind = "GC9307 mirrored";
    ESP_LOGI(TAG, "LovyanGFX init ok (%ux%u, panel 0x%06lX %s, pclk %d MHz)",
             cfg->width, cfg->height, (unsigned long)id, kind,
             LCD_FREQ_WRITE_HZ / 1000000);

    /* 스프라이트 생성 (PSRAM 우선) */
    size_t need = (size_t)cfg->width * cfg->height * 2;
    s_sprite = new lgfx::LGFX_Sprite(&s_tft);
    if (s_sprite) {
        s_sprite->setColorDepth(16);
        s_sprite->setPsram(cfg->use_psram);
        if (s_sprite->createSprite(cfg->width, cfg->height)) {
            s_use_sprite = true;
            s_pixbuf = (uint16_t *)s_sprite->getBuffer();
            s_clip_l = 0; s_clip_t = 0; s_clip_r = (int16_t)cfg->width; s_clip_b = (int16_t)cfg->height;
            /* 그리기는 항상 패널 안으로 클립한다 (음수/초과 좌표 차단) */
            s_sprite->setClipRect(0, 0, cfg->width, cfg->height);
            s_sprite->fillScreen(0);
            ESP_LOGI(TAG, "sprite %ux%u (%u KB, %s)", cfg->width, cfg->height,
                     (unsigned)(need / 1024), cfg->use_psram ? "PSRAM" : "internal");
            if (!s_shadow) {
                s_shadow = (uint16_t *)heap_caps_malloc(need,
                                                        MALLOC_CAP_SPIRAM |
                                                        MALLOC_CAP_8BIT);
                if (s_shadow) {
                    memset(s_shadow, 0, need);
                }
            }
        } else {
            ESP_LOGW(TAG, "sprite alloc failed — direct render");
            delete s_sprite;
            s_sprite = nullptr;
        }
    }

    ESP_RETURN_ON_ERROR(backlight_init(cfg->pin_bl, 0), TAG, "backlight");
    s_inited = true;
    return ESP_OK;
}

bool display_has_sprite(void)
{
    return s_use_sprite;
}

esp_err_t display_capture_png(void **data, size_t *len)
{
    if (!s_inited || !s_use_sprite || !data || !len) {
        return ESP_ERR_INVALID_STATE;
    }
    size_t n = 0;
    void *png = s_sprite->createPng(&n, 0, 0, s_w, s_h);
    if (!png || n == 0) {
        free(png);
        return ESP_FAIL;
    }
    *data = png;
    *len = n;
    return ESP_OK;
}

void display_capture_free(void *data)
{
    free(data);
}

esp_err_t display_fill_screen(uint16_t color)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_FILL_SCREEN, 0, 0, 0, 0, color, 0, 0, 0, 0, NULL);
        return ESP_OK;
    }
    canvas()->fillRect(0, 0, s_w, s_h, color);
    display_invalidate_all();
    return ESP_OK;
}

esp_err_t display_fill_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                            uint16_t color)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_FILL_RECT, x, y, w, h, color, 0, 0, 0, 0, NULL);
        return ESP_OK;
    }
    canvas()->fillRect(x, y, w, h, color);
    display_mark_dirty(x, y, w, h);
    return ESP_OK;
}

esp_err_t display_draw_qr(const char *text, int16_t x, int16_t y,
                          uint8_t scale, uint16_t fg, uint16_t bg)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    ESP_RETURN_ON_FALSE(text && scale > 0, ESP_ERR_INVALID_ARG, TAG, "bad qr");
    if (!display_owner_is_current()) {
        ESP_LOGW(TAG, "qr draw ignored (not the display task)");
        return ESP_ERR_INVALID_STATE;
    }

    static uint8_t modules[256];
    QRCode qr;
    if (lgfx_qrcode_initText(&qr, modules, 3, ECC_LOW, text) != 0) {
        return ESP_ERR_INVALID_ARG;
    }

    int16_t w = (int16_t)qr.size * scale;
    canvas()->fillRect(x, y, w, w, bg);
    for (uint8_t my = 0; my < qr.size; ++my) {
        for (uint8_t mx = 0; mx < qr.size; ++mx) {
            if (lgfx_qrcode_getModule(&qr, mx, my)) {
                canvas()->fillRect(x + mx * scale, y + my * scale,
                                   scale, scale, fg);
            }
        }
    }
    display_mark_dirty(x, y, (uint16_t)w, (uint16_t)w);
    return ESP_OK;
}

esp_err_t display_draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                            uint16_t color)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_LINE, x0, y0, (uint16_t)(int16_t)x1, (uint16_t)(int16_t)y1,
                 color, 0, 0, 0, 0, NULL);
        return ESP_OK;
    }
    canvas()->drawLine(x0, y0, x1, y1, color);
    int16_t x = x0 < x1 ? x0 : x1;
    int16_t y = y0 < y1 ? y0 : y1;
    uint16_t w = (uint16_t)((x0 < x1 ? x1 - x0 : x0 - x1) + 1);
    uint16_t h = (uint16_t)((y0 < y1 ? y1 - y0 : y0 - y1) + 1);
    display_mark_dirty(x, y, w, h);
    return ESP_OK;
}

esp_err_t display_set_clip(int16_t x, int16_t y, uint16_t w, uint16_t h)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_SET_CLIP, x, y, w, h, 0, 0, 0, 0, 0, NULL);
        return ESP_OK;
    }
    canvas()->setClipRect(x, y, w, h);
    {
        int32_t x0 = x, y0 = y, x1 = (int32_t)x + w, y1 = (int32_t)y + h;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > s_w) x1 = s_w;
        if (y1 > s_h) y1 = s_h;
        s_clip_l = (int16_t)x0; s_clip_t = (int16_t)y0;
        s_clip_r = (int16_t)x1; s_clip_b = (int16_t)y1;
    }
    return ESP_OK;
}

void display_clear_clip(void)
{
    if (!display_owner_is_current()) {
        defer_op(DOP_CLEAR_CLIP, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
        return;
    }
    if (s_inited) {
        canvas()->clearClipRect();
    }
    s_clip_l = 0; s_clip_t = 0; s_clip_r = s_w; s_clip_b = s_h;
}

esp_err_t display_draw_rgb565(int16_t x, int16_t y, uint16_t w, uint16_t h,
                              const uint16_t *data)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    ESP_RETURN_ON_FALSE(data && w && h, ESP_ERR_INVALID_ARG, TAG, "bad blit");
    if (!display_owner_is_current()) {
        ESP_LOGW(TAG, "blit ignored (not the display task)");
        return ESP_ERR_INVALID_STATE;
    }
    canvas()->pushImage(x, y, w, h, data);
    display_mark_dirty(x, y, w, h);
    return ESP_OK;
}

esp_err_t display_draw_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                            uint16_t color)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_DRAW_RECT, x, y, w, h, color, 0, 0, 0, 0, NULL);
        return ESP_OK;
    }
    canvas()->drawRect(x, y, w, h, color);
    display_mark_dirty(x, y, w, h);
    return ESP_OK;
}

esp_err_t display_fill_round_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                  uint16_t r, uint16_t color)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_FILL_ROUND_RECT, x, y, w, h, color, 0, 0, 0, r, NULL);
        return ESP_OK;
    }
    canvas()->fillRoundRect(x, y, w, h, r, color);
    display_mark_dirty(x, y, w, h);
    return ESP_OK;
}

esp_err_t display_draw_round_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                  uint16_t r, uint16_t color)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_DRAW_ROUND_RECT, x, y, w, h, color, 0, 0, 0, r, NULL);
        return ESP_OK;
    }
    canvas()->drawRoundRect(x, y, w, h, r, color);
    display_mark_dirty(x, y, w, h);
    return ESP_OK;
}

esp_err_t display_fill_circle(int16_t cx, int16_t cy, uint16_t r, uint16_t color)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_FILL_CIRCLE, cx, cy, r, 0, color, 0, 0, 0, 0, NULL);
        return ESP_OK;
    }
    canvas()->fillCircle(cx, cy, r, color);
    display_mark_dirty((int16_t)(cx - r), (int16_t)(cy - r),
                       (uint16_t)(r * 2 + 1), (uint16_t)(r * 2 + 1));
    return ESP_OK;
}

esp_err_t display_draw_circle(int16_t cx, int16_t cy, uint16_t r, uint16_t color)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_DRAW_CIRCLE, cx, cy, r, 0, color, 0, 0, 0, 0, NULL);
        return ESP_OK;
    }
    canvas()->drawCircle(cx, cy, r, color);
    display_mark_dirty((int16_t)(cx - r), (int16_t)(cy - r),
                       (uint16_t)(r * 2 + 1), (uint16_t)(r * 2 + 1));
    return ESP_OK;
}

/* 0..359도 단위원 테이블 {sin, -cos} * 1000 — 0도가 12시, 시계방향 */
static const int16_t ARC_UNIT[360][2] = {
    {   0,-1000}, {  17,-1000}, {  35, -999}, {  52, -999}, {  70, -998}, {  87, -996},
    { 105, -995}, { 122, -993}, { 139, -990}, { 156, -988}, { 174, -985}, { 191, -982},
    { 208, -978}, { 225, -974}, { 242, -970}, { 259, -966}, { 276, -961}, { 292, -956},
    { 309, -951}, { 326, -946}, { 342, -940}, { 358, -934}, { 375, -927}, { 391, -921},
    { 407, -914}, { 423, -906}, { 438, -899}, { 454, -891}, { 469, -883}, { 485, -875},
    { 500, -866}, { 515, -857}, { 530, -848}, { 545, -839}, { 559, -829}, { 574, -819},
    { 588, -809}, { 602, -799}, { 616, -788}, { 629, -777}, { 643, -766}, { 656, -755},
    { 669, -743}, { 682, -731}, { 695, -719}, { 707, -707}, { 719, -695}, { 731, -682},
    { 743, -669}, { 755, -656}, { 766, -643}, { 777, -629}, { 788, -616}, { 799, -602},
    { 809, -588}, { 819, -574}, { 829, -559}, { 839, -545}, { 848, -530}, { 857, -515},
    { 866, -500}, { 875, -485}, { 883, -469}, { 891, -454}, { 899, -438}, { 906, -423},
    { 914, -407}, { 921, -391}, { 927, -375}, { 934, -358}, { 940, -342}, { 946, -326},
    { 951, -309}, { 956, -292}, { 961, -276}, { 966, -259}, { 970, -242}, { 974, -225},
    { 978, -208}, { 982, -191}, { 985, -174}, { 988, -156}, { 990, -139}, { 993, -122},
    { 995, -105}, { 996,  -87}, { 998,  -70}, { 999,  -52}, { 999,  -35}, {1000,  -17},
    {1000,    0}, {1000,   17}, { 999,   35}, { 999,   52}, { 998,   70}, { 996,   87},
    { 995,  105}, { 993,  122}, { 990,  139}, { 988,  156}, { 985,  174}, { 982,  191},
    { 978,  208}, { 974,  225}, { 970,  242}, { 966,  259}, { 961,  276}, { 956,  292},
    { 951,  309}, { 946,  326}, { 940,  342}, { 934,  358}, { 927,  375}, { 921,  391},
    { 914,  407}, { 906,  423}, { 899,  438}, { 891,  454}, { 883,  469}, { 875,  485},
    { 866,  500}, { 857,  515}, { 848,  530}, { 839,  545}, { 829,  559}, { 819,  574},
    { 809,  588}, { 799,  602}, { 788,  616}, { 777,  629}, { 766,  643}, { 755,  656},
    { 743,  669}, { 731,  682}, { 719,  695}, { 707,  707}, { 695,  719}, { 682,  731},
    { 669,  743}, { 656,  755}, { 643,  766}, { 629,  777}, { 616,  788}, { 602,  799},
    { 588,  809}, { 574,  819}, { 559,  829}, { 545,  839}, { 530,  848}, { 515,  857},
    { 500,  866}, { 485,  875}, { 469,  883}, { 454,  891}, { 438,  899}, { 423,  906},
    { 407,  914}, { 391,  921}, { 375,  927}, { 358,  934}, { 342,  940}, { 326,  946},
    { 309,  951}, { 292,  956}, { 276,  961}, { 259,  966}, { 242,  970}, { 225,  974},
    { 208,  978}, { 191,  982}, { 174,  985}, { 156,  988}, { 139,  990}, { 122,  993},
    { 105,  995}, {  87,  996}, {  70,  998}, {  52,  999}, {  35,  999}, {  17, 1000},
    {   0, 1000}, { -17, 1000}, { -35,  999}, { -52,  999}, { -70,  998}, { -87,  996},
    {-105,  995}, {-122,  993}, {-139,  990}, {-156,  988}, {-174,  985}, {-191,  982},
    {-208,  978}, {-225,  974}, {-242,  970}, {-259,  966}, {-276,  961}, {-292,  956},
    {-309,  951}, {-326,  946}, {-342,  940}, {-358,  934}, {-375,  927}, {-391,  921},
    {-407,  914}, {-423,  906}, {-438,  899}, {-454,  891}, {-469,  883}, {-485,  875},
    {-500,  866}, {-515,  857}, {-530,  848}, {-545,  839}, {-559,  829}, {-574,  819},
    {-588,  809}, {-602,  799}, {-616,  788}, {-629,  777}, {-643,  766}, {-656,  755},
    {-669,  743}, {-682,  731}, {-695,  719}, {-707,  707}, {-719,  695}, {-731,  682},
    {-743,  669}, {-755,  656}, {-766,  643}, {-777,  629}, {-788,  616}, {-799,  602},
    {-809,  588}, {-819,  574}, {-829,  559}, {-839,  545}, {-848,  530}, {-857,  515},
    {-866,  500}, {-875,  485}, {-883,  469}, {-891,  454}, {-899,  438}, {-906,  423},
    {-914,  407}, {-921,  391}, {-927,  375}, {-934,  358}, {-940,  342}, {-946,  326},
    {-951,  309}, {-956,  292}, {-961,  276}, {-966,  259}, {-970,  242}, {-974,  225},
    {-978,  208}, {-982,  191}, {-985,  174}, {-988,  156}, {-990,  139}, {-993,  122},
    {-995,  105}, {-996,   87}, {-998,   70}, {-999,   52}, {-999,   35}, {-1000,   17},
    {-1000,    0}, {-1000,  -17}, {-999,  -35}, {-999,  -52}, {-998,  -70}, {-996,  -87},
    {-995, -105}, {-993, -122}, {-990, -139}, {-988, -156}, {-985, -174}, {-982, -191},
    {-978, -208}, {-974, -225}, {-970, -242}, {-966, -259}, {-961, -276}, {-956, -292},
    {-951, -309}, {-946, -326}, {-940, -342}, {-934, -358}, {-927, -375}, {-921, -391},
    {-914, -407}, {-906, -423}, {-899, -438}, {-891, -454}, {-883, -469}, {-875, -485},
    {-866, -500}, {-857, -515}, {-848, -530}, {-839, -545}, {-829, -559}, {-819, -574},
    {-809, -588}, {-799, -602}, {-788, -616}, {-777, -629}, {-766, -643}, {-755, -656},
    {-743, -669}, {-731, -682}, {-719, -695}, {-707, -707}, {-695, -719}, {-682, -731},
    {-669, -743}, {-656, -755}, {-643, -766}, {-629, -777}, {-616, -788}, {-602, -799},
    {-588, -809}, {-574, -819}, {-559, -829}, {-545, -839}, {-530, -848}, {-515, -857},
    {-500, -866}, {-485, -875}, {-469, -883}, {-454, -891}, {-438, -899}, {-423, -906},
    {-407, -914}, {-391, -921}, {-375, -927}, {-358, -934}, {-342, -940}, {-326, -946},
    {-309, -951}, {-292, -956}, {-276, -961}, {-259, -966}, {-242, -970}, {-225, -974},
    {-208, -978}, {-191, -982}, {-174, -985}, {-156, -988}, {-139, -990}, {-122, -993},
    {-105, -995}, { -87, -996}, { -70, -998}, { -52, -999}, { -35, -999}, { -17,-1000},
};

esp_err_t display_draw_arc(int16_t cx, int16_t cy, uint16_t r_out, uint16_t r_in,
                           uint16_t end_deg, uint16_t color)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_ARC, cx, cy, r_out, r_in, color, 0, 0, 0, end_deg, NULL);
        return ESP_OK;
    }
    if (r_out < r_in) {
        uint16_t t = r_out; r_out = r_in; r_in = t;
    }
    if (end_deg > 360) {
        end_deg = 360;
    }
    lgfx::LovyanGFX *c = canvas();
    for (uint16_t deg = 0; deg < end_deg; ++deg) {
        int16_t ux = ARC_UNIT[deg][0];
        int16_t uy = ARC_UNIT[deg][1];
        for (uint16_t rr = r_in; rr <= r_out; ++rr) {
            c->drawPixel((int16_t)(cx + (ux * rr) / 1000),
                         (int16_t)(cy + (uy * rr) / 1000), color);
        }
    }
    display_mark_dirty((int16_t)(cx - r_out), (int16_t)(cy - r_out),
                       (uint16_t)(r_out * 2 + 1), (uint16_t)(r_out * 2 + 1));
    return ESP_OK;
}

esp_err_t display_read_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                            uint16_t *out)
{
    ESP_RETURN_ON_FALSE(s_inited && out && w && h, ESP_ERR_INVALID_ARG, TAG,
                        "bad read");
    ESP_RETURN_ON_FALSE(s_use_sprite, ESP_ERR_NOT_SUPPORTED, TAG, "no sprite");
    s_sprite->readRect(x, y, w, h, out);
    return ESP_OK;
}

/* 스프라이트 원시 픽셀 버퍼(swap565 단어) 포인터. 화면 전환 애니메이션이
   한 번 찍어 둔 스냅샷을 memcpy 로 합성할 때만 쓴다. */
uint16_t *display_sprite_words(void)
{
    if (!s_inited || !s_use_sprite || !s_pixbuf ||
        !display_owner_is_current()) {
        return nullptr;
    }
    return s_pixbuf;
}

static inline uint16_t sprite_raw(uint16_t rgb565);

/* FoxClover 2.2.2: scroll pixels inside a clipped rectangle by (dx, dy) in a
   single deferred command. Positive dx/dy moves content right/down; vacated
   columns/rows are filled with `fill` (logical RGB565). Coordinates are
   clamped to the screen; |dx| >= w or |dy| >= h fills the whole rectangle. */
esp_err_t display_scroll_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,
                              int16_t dx, int16_t dy, uint16_t fill)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    if (!display_owner_is_current()) {
        defer_op(DOP_SCROLL_RECT, x, y, w, h, fill, (uint16_t)(int16_t)dx,
                 0, 0, (uint16_t)(int16_t)dy, NULL);
        return ESP_OK;
    }
    if (w == 0 || h == 0) {
        return ESP_OK;
    }
    if (!s_use_sprite || !s_pixbuf) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    scroll_rect_t r;
    if (!scroll_rect_clamp(x, y, w, h, s_w, s_h, &r)) {
        return ESP_OK;
    }
    scroll_rect_apply(s_pixbuf, s_w, s_w, s_h, x, y, w, h, dx, dy,
                      sprite_raw(fill));
    display_mark_dirty((int16_t)r.x0, (int16_t)r.y0,
                       (uint16_t)(r.x1 - r.x0), (uint16_t)(r.y1 - r.y0));
    return ESP_OK;
}


/* --------------------------------------------------------------------------
 * 4bpp anti-aliased text (Liberation Sans Bold glyph tables, aafont.c)
 *
 * Every pixel is blended between the foreground and the caller's exact
 * RGB565 background colour, so glyph edges never pick up a halo from a
 * different surface colour. Wide code points (Hangul, Cyrillic) are drawn
 * from the 16x16 cells resampled to the same line box, sharing one baseline
 * and one optical size with the Latin glyphs.
 * ------------------------------------------------------------------------ */

static const aafont_t *aa_font_of(display_font_t font)
{
    switch (font) {
    case DISPLAY_FONT_TINY:   return &aa_font_tiny;
    case DISPLAY_FONT_SMALL:  return &aa_font_small;
    case DISPLAY_FONT_LARGE:  return &aa_font_large;
    case DISPLAY_FONT_DIGIT:  return &aa_font_hero;
    case DISPLAY_FONT_HERO:   return &aa_font_hero;
    case DISPLAY_FONT_TEXT48: return &aa_font_large;
    }
    return &aa_font_tiny;
}

static inline uint16_t blend565(uint16_t bg, uint16_t fg, unsigned a)
{
    if (a == 0) {
        return bg;
    }
    if (a >= 15) {
        return fg;
    }
    int br = (bg >> 11) & 0x1F, bgc = (bg >> 5) & 0x3F, bb = bg & 0x1F;
    int fr = (fg >> 11) & 0x1F, fgc = (fg >> 5) & 0x3F, fb = fg & 0x1F;
    int r = br + ((fr - br) * (int)a) / 15;
    int g = bgc + ((fgc - bgc) * (int)a) / 15;
    int b = bb + ((fb - bb) * (int)a) / 15;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

/* LGFX_Sprite at 16-bit depth stores swap565_t: every pixel word is the
 * byte-swapped (big-endian) form of the logical RGB565 colour, because
 * LovyanGFX's colour conversion swaps bytes for the panel bus and
 * display_flush() writes the raw sprite words straight to the TFT.
 * canvas() calls (fillRect/drawPixel/...) go through that conversion;
 * the fast path below writes the raw buffer directly, so it has to store
 * the same swapped word.  Callers always blend in logical RGB565 first
 * (blend565) and hand the final colour here, which is swapped exactly once. */
static inline uint16_t sprite_raw(uint16_t rgb565)
{
    return __builtin_bswap16(rgb565);
}

static inline void aa_putpixel(int x, int y, uint16_t color)
{
    if (x < s_clip_l || x >= s_clip_r || y < s_clip_t || y >= s_clip_b) {
        return;
    }
    if (s_pixbuf) {
        s_pixbuf[y * s_w + x] = sprite_raw(color);
    } else {
        canvas()->drawPixel(x, y, color);
    }
}

esp_err_t display_draw_bitmap_1bpp(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                   const uint8_t *data, uint16_t fg, uint16_t bg)
{
    ESP_RETURN_ON_FALSE(s_inited, ESP_ERR_INVALID_STATE, TAG, "not init");
    ESP_RETURN_ON_FALSE(data && w && h, ESP_ERR_INVALID_ARG, TAG, "bad bitmap");
    const size_t rb = ((size_t)w + 7u) / 8u;
    size_t need = rb * (size_t)h;
    if (!display_owner_is_current()) {
        if (!s_cmd_mtx || !s_cmd || !s_bmp) {
            return ESP_ERR_INVALID_STATE;
        }
        xSemaphoreTake(s_cmd_mtx, portMAX_DELAY);
        if (s_cmd_head - s_cmd_tail >= DISPLAY_CMD_MAX ||
            (size_t)s_bmp_len + need > DISPLAY_BMP_MAX) {
            ++s_cmd_dropped;
            xSemaphoreGive(s_cmd_mtx);
            return ESP_ERR_NO_MEM;
        }
        memcpy(&s_bmp[s_bmp_len], data, need);
        display_cmd_t *d = &s_cmd[s_cmd_head % DISPLAY_CMD_MAX];
        memset(d, 0, sizeof(*d));
        d->op = DOP_BITMAP;
        d->x = x;
        d->y = y;
        d->w = w;
        d->h = h;
        d->c1 = fg;
        d->c2 = bg;
        d->toff = s_bmp_len;
        d->tlen = (uint16_t)need;
        s_bmp_len = (uint16_t)(s_bmp_len + need);
        ++s_cmd_head;
        xSemaphoreGive(s_cmd_mtx);
        return ESP_OK;
    }
    for (uint16_t gy = 0; gy < h; ++gy) {
        const uint8_t *row = data + (size_t)gy * rb;
        for (uint16_t gx = 0; gx < w; ++gx) {
            bool on = ((row[gx >> 3] >> (7 - (gx & 7))) & 1u) != 0;
            aa_putpixel((int)x + (int)gx, (int)y + (int)gy, on ? fg : bg);
        }
    }
    display_mark_dirty(x, y, w, h);
    return ESP_OK;
}

/* Alpha-only pixel: skip a==0, blend onto the existing sprite pixel. */
static inline void aa_putpixel_blend(int x, int y, uint16_t fg, unsigned a)
{
    if (a == 0 || x < s_clip_l || x >= s_clip_r || y < s_clip_t ||
        y >= s_clip_b) {
        return;
    }
    if (a >= 15) {
        aa_putpixel(x, y, fg);
        return;
    }
    if (s_pixbuf) {
        uint16_t cur = __builtin_bswap16(s_pixbuf[y * s_w + x]);
        s_pixbuf[y * s_w + x] = sprite_raw(blend565(cur, fg, a));
    } else {
        canvas()->drawPixel(x, y, fg);
    }
}

static uint16_t aa_glyph_adv(const aafont_t *f, uint32_t cp)
{
    const aaglyph_t *g = aa_lookup(f, cp);
    if (g) {
        return g->adv;
    }
    return f->line_h;          /* CJK / Cyrillic cell is one line box wide */
}

static uint16_t aa_text_width(const aafont_t *f, const char *text)
{
    uint16_t w = 0;
    const char *p = text;
    while (*p) {
        int len = 1;
        uint32_t cp = krfont_utf8_next(p, &len);
        w = (uint16_t)(w + aa_glyph_adv(f, cp));
        p += len;
    }
    return w;
}

/* Crisp 1bpp cell: each source pixel becomes exactly one fg/bg pixel. */
static void aa_draw_1bpp(int x, int y, int w, int h, const uint8_t *g,
                         uint16_t fg, uint16_t bg)
{
    for (int dy = 0; dy < h; ++dy) {
        uint16_t row = (uint16_t)((g[dy * 2] << 8) | g[dy * 2 + 1]);
        for (int dx = 0; dx < w; ++dx) {
            bool on = ((row >> (15 - dx)) & 1u) != 0;
            if (!on && s_text_alpha_only) {
                continue;
            }
            aa_putpixel(x + dx, y + dy, on ? fg : bg);
        }
    }
}

/* 16x16 1bpp wide cell resampled (bilinear) to cell x cell, alpha blended.
   FoxClover 2.2.10: TINY (10 px) Hangul comes from the native 10x10 Galmuri9
   table (kr10) instead of shrinking kr16; rare syllables still fall back to
   kr16 with contrast enhancement. Kana / joyo kanji / Simplified Chinese come
   from the deduplicated cjk16 table (exact 1:1 at 16 px, resampled larger). */
static void aa_draw_cell(int x, int y, int cell, uint32_t cp,
                         uint16_t fg, uint16_t bg)
{
    if (cell <= 0) {
        return;
    }
    bool tiny_kr = false;
    const uint8_t *g = NULL;
    if (cell == KRFONT10_W) {
        g = kr10_glyph(cp);
        if (g) {
            aa_draw_1bpp(x, y, KRFONT10_W, KRFONT10_H, g, fg, bg);
            return;
        }
    }
    g = krfont16_glyph(cp);
    if (g) {
        tiny_kr = (cell <= 10);
    }
    if (!g) {
        g = cjk16_glyph(cp);
    }
    if (!g) {
        g = cyrfont16_glyph(cp);
    }
    if (!g) {
        /* unknown glyph: hollow box of the line box size */
        for (int dy = 0; dy < cell; ++dy) {
            for (int dx = 0; dx < cell; ++dx) {
                bool on = (dx == 0 || dy == 0 ||
                           dx == cell - 1 || dy == cell - 1);
                aa_putpixel(x + dx, y + dy, on ? fg : bg);
            }
        }
        return;
    }
    if (cell == 16) {
        /* 1:1 crisp cell (kr16 / cjk16 share the 16x16, 32-byte layout) */
        aa_draw_1bpp(x, y, 16, 16, g, fg, bg);
        return;
    }
    /* resample 16x16 -> cell x cell (bilinear, contrast-boosted for tiny) */
    for (int dy = 0; dy < cell; ++dy) {
        int fy = ((dy * 2 + 1) * 16 * 256) / (cell * 2) - 128;
        int y0 = fy >> 8;
        int wy = fy & 255;
        if (y0 < 0) { y0 = 0; wy = 0; }
        if (y0 > 15) { y0 = 15; wy = 0; }
        int y1 = (y0 < 15) ? y0 + 1 : 15;
        uint16_t r0 = (uint16_t)((g[y0 * 2] << 8) | g[y0 * 2 + 1]);
        uint16_t r1 = (uint16_t)((g[y1 * 2] << 8) | g[y1 * 2 + 1]);
        for (int dx = 0; dx < cell; ++dx) {
            int fx = ((dx * 2 + 1) * 16 * 256) / (cell * 2) - 128;
            int x0 = fx >> 8;
            int wx = fx & 255;
            if (x0 < 0) { x0 = 0; wx = 0; }
            if (x0 > 15) { x0 = 15; wx = 0; }
            int x1 = (x0 < 15) ? x0 + 1 : 15;
            int b00 = (r0 >> (15 - x0)) & 1;
            int b10 = (r0 >> (15 - x1)) & 1;
            int b01 = (r1 >> (15 - x0)) & 1;
            int b11 = (r1 >> (15 - x1)) & 1;
            /* Bilinear coverage in 0..65536 (Q16), then round to 4-bit alpha
               with shift-only math (no /255: the old (v>>16)*15/255 form
               evaluated to 0 for every pixel and made CJK/Cyrillic vanish). */
            int acc = b00 * (256 - wx) * (256 - wy) +
                      b10 * wx * (256 - wy) +
                      b01 * (256 - wx) * wy +
                      b11 * wx * wy;              /* 0..65536 */
            unsigned a = (unsigned)((acc * 15 + 32768) >> 16);
            if (tiny_kr) {
                a = (a * 3u) / 2u;      /* 2.2.10: contrast boost for rare Hangul */
            }
            if (a > 15) {
                a = 15;
            }
            if (s_text_alpha_only) {
                if (a > 0) {
                    aa_putpixel_blend(x + dx, y + dy, fg, a);
                }
            } else {
                uint16_t col;
                if (a == 0) {
                    col = bg;
                } else if (a == 15) {
                    col = fg;
                } else {
                    col = blend565(bg, fg, a);
                }
                aa_putpixel(x + dx, y + dy, col);
            }
        }
    }
}

static void aa_draw_glyph(const aafont_t *f, int pen, int ty, int baseline,
                          const aaglyph_t *g, uint16_t fg, uint16_t bg,
                          int scale)
{
    if (!g || g->w == 0 || g->h == 0) {
        return;
    }
    const uint8_t *src = f->data + g->off;
    const int rowbytes = ((int)g->w + 1) >> 1;
    const int left = pen + (int)g->left * scale;
    const int top = baseline + (int)g->top * scale;
    const int adv_end = pen + (int)g->adv * scale;
    const int line_bot = ty + (int)f->line_h * scale;

    for (int gy = 0; gy < g->h; ++gy) {
        const uint8_t *row = src + gy * rowbytes;
        const int py = top + gy * scale;
        for (int gx = 0; gx < g->w; ++gx) {
            uint8_t byte = row[gx >> 1];
            unsigned a = (gx & 1) ? (byte & 0x0F) : (byte >> 4);
            int px = left + gx * scale;
            if (s_text_alpha_only) {
                if (a > 0) {
                    for (int sy = 0; sy < scale; ++sy) {
                        for (int sx = 0; sx < scale; ++sx) {
                            aa_putpixel_blend(px + sx, py + sy, fg, a);
                        }
                    }
                }
            } else if (scale == 1) {
                bool in_box = (px >= pen && px < adv_end &&
                               py >= ty && py < line_bot);
                if (a == 0) {
                    if (in_box) {
                        aa_putpixel(px, py, bg);
                    }
                } else if (a == 15) {
                    /* opaque ink (even when it overhangs the advance box) */
                    aa_putpixel(px, py, fg);
                } else {
                    aa_putpixel(px, py, blend565(bg, fg, a));
                }
            } else {
                for (int sy = 0; sy < scale; ++sy) {
                    for (int sx = 0; sx < scale; ++sx) {
                        int qx = px + sx;
                        int qy = py + sy;
                        bool in_box = (qx >= pen && qx < adv_end &&
                                       qy >= ty && qy < line_bot);
                        if (a == 0) {
                            if (in_box) {
                                aa_putpixel(qx, qy, bg);
                            }
                        } else if (a == 15) {
                            aa_putpixel(qx, qy, fg);
                        } else {
                            aa_putpixel(qx, qy, blend565(bg, fg, a));
                        }
                    }
                }
            }
        }
    }
}

static void aa_draw_run(int tx, int ty, const char *text, const aafont_t *f,
                        uint16_t fg, uint16_t bg, int scale)
{
    const int baseline = ty + (int)f->ascent * scale;
    int pen = tx;
    const char *p = text;
    while (*p) {
        int len = 1;
        uint32_t cp = krfont_utf8_next(p, &len);
        const aaglyph_t *g = aa_lookup(f, cp);
        if (g) {
            aa_draw_glyph(f, pen, ty, baseline, g, fg, bg, scale);
            pen += (int)g->adv * scale;
        } else {
            int cell = (int)f->line_h * scale;
            aa_draw_cell(pen, ty, cell, cp, fg, bg);
            pen += cell;
        }
        p += len;
    }
}

static void aa_datum_box(int16_t x, int16_t y, int w, int fh,
                         display_datum_t datum, int *tx, int *ty)
{
    int px = x, py = y;
    switch (datum) {
    case DISPLAY_DATUM_TC: px = x - w / 2; py = y; break;
    case DISPLAY_DATUM_TR: px = x - w;     py = y; break;
    case DISPLAY_DATUM_ML: px = x;         py = y - fh / 2; break;
    case DISPLAY_DATUM_MC: px = x - w / 2; py = y - fh / 2; break;
    case DISPLAY_DATUM_MR: px = x - w;     py = y - fh / 2; break;
    case DISPLAY_DATUM_BL: px = x;         py = y - fh; break;
    case DISPLAY_DATUM_BC: px = x - w / 2; py = y - fh; break;
    case DISPLAY_DATUM_BR: px = x - w;     py = y - fh; break;
    case DISPLAY_DATUM_TL:
    default: break;
    }
    *tx = px;
    *ty = py;
}

/* Percent scale -> integer scale (fractional scaling of a bitmap looks
   fuzzy, so 100% stays 1x, >=150% is 2x, >=250% is 3x). */
static uint8_t pct_scale(uint16_t pct)
{
    if (pct >= 250) {
        return 3;
    }
    if (pct >= 150) {
        return 2;
    }
    return 1;
}

uint16_t display_draw_text(int16_t x, int16_t y, const char *text,
                           display_font_t font, uint16_t fg, uint16_t bg,
                           display_datum_t datum)
{
    if (!text || !*text || !s_inited) {
        return 0;
    }
    if (!display_owner_is_current()) {
        defer_op(DOP_TEXT, x, y, 0, 0, fg, bg, (uint8_t)font, (uint8_t)datum, 0, text);
        return 0;
    }
    const aafont_t *f = aa_font_of(font);
    uint16_t w = aa_text_width(f, text);
    int tx = 0, ty = 0;
    aa_datum_box(x, y, w, f->line_h, datum, &tx, &ty);
    aa_draw_run(tx, ty, text, f, fg, bg, 1);
    display_mark_dirty((int16_t)tx, (int16_t)(ty - 2),
                       (uint16_t)((w > 0) ? w : 1),
                       (uint16_t)(f->line_h + 4));
    return w;
}

uint16_t display_draw_text_alpha(int16_t x, int16_t y, const char *text,
                                 display_font_t font, uint16_t fg,
                                 display_datum_t datum)
{
    if (!text || !*text || !s_inited || !display_owner_is_current()) {
        return 0;
    }
    const aafont_t *f = aa_font_of(font);
    uint16_t w = aa_text_width(f, text);
    int tx = 0, ty = 0;
    aa_datum_box(x, y, w, f->line_h, datum, &tx, &ty);
    s_text_alpha_only = true;
    aa_draw_run(tx, ty, text, f, fg, 0, 1);
    s_text_alpha_only = false;
    display_mark_dirty((int16_t)tx, (int16_t)(ty - 2),
                       (uint16_t)((w > 0) ? w : 1),
                       (uint16_t)(f->line_h + 4));
    return w;
}

/* ---- 텍스트 폭 캐시 -------------------------------------------------------
 * 같은 문자열·폰트를 매 프레임 다시 측정하지 않는다. 폰트는 바뀌지 않으므로
 * (문자열, 폰트, 배율) 키로 폭만 기억한다. 짧은 문자열만 캐시한다.
 */
#define WCACHE_SLOTS 32
#define WCACHE_TEXT  24

typedef struct {
    uint16_t key;      /* font | scale << 8 | pct flag */
    uint16_t len;
    uint16_t width;
    char     text[WCACHE_TEXT];
} width_cache_t;

static width_cache_t s_wcache[WCACHE_SLOTS];
static uint32_t s_wcache_hit, s_wcache_miss;

static uint16_t wcache_hash(const char *s)
{
    uint32_t h = 5381;
    while (*s) {
        h = h * 33u + (uint8_t)*s++;
    }
    return (uint16_t)(h ^ (h >> 16));
}

static bool wcache_get(uint16_t key, const char *text, uint16_t *w)
{
    size_t n = strlen(text);
    if (n == 0 || n >= WCACHE_TEXT) {
        return false;
    }
    width_cache_t *e = &s_wcache[wcache_hash(text) % WCACHE_SLOTS];
    if (e->key == key && e->len == n && memcmp(e->text, text, n) == 0) {
        *w = e->width;
        ++s_wcache_hit;
        return true;
    }
    return false;
}

static void wcache_put(uint16_t key, const char *text, uint16_t w)
{
    size_t n = strlen(text);
    if (n == 0 || n >= WCACHE_TEXT) {
        return;
    }
    width_cache_t *e = &s_wcache[wcache_hash(text) % WCACHE_SLOTS];
    e->key = key;
    e->len = (uint16_t)n;
    e->width = w;
    memcpy(e->text, text, n);
    e->text[n] = '\0';
    ++s_wcache_miss;
}

void display_text_width_stats(uint32_t *hits, uint32_t *misses)
{
    if (hits) *hits = s_wcache_hit;
    if (misses) *misses = s_wcache_miss;
}

uint16_t display_draw_text_scaled(int16_t x, int16_t y, const char *text,
                                  display_font_t font, uint16_t fg, uint16_t bg,
                                  display_datum_t datum, uint8_t scale)
{
    if (!text || !*text || !s_inited) {
        return 0;
    }
    if (scale < 1) {
        scale = 1;
    }
    if (!display_owner_is_current()) {
        defer_op(DOP_TEXT_SCALED, x, y, 0, 0, fg, bg, (uint8_t)font,
                 (uint8_t)datum, scale, text);
        return 0;
    }
    const aafont_t *f = aa_font_of(font);
    uint16_t w = (uint16_t)(aa_text_width(f, text) * scale);
    int tx = 0, ty = 0;
    aa_datum_box(x, y, w, f->line_h * scale, datum, &tx, &ty);
    aa_draw_run(tx, ty, text, f, fg, bg, scale);
    display_mark_dirty((int16_t)tx, (int16_t)(ty - 2), (uint16_t)(w ? w : 1),
                       (uint16_t)(f->line_h * scale + 4));
    return w;
}

uint16_t display_text_width_scaled(const char *text, display_font_t font,
                                   uint8_t scale)
{
    if (!text || !*text || !s_inited) {
        return 0;
    }
    if (scale < 1) {
        scale = 1;
    }
    uint16_t key = (uint16_t)((uint16_t)font | ((uint16_t)scale << 8));
    uint16_t w;
    if (wcache_get(key, text, &w)) {
        return w;
    }
    w = (uint16_t)(aa_text_width(aa_font_of(font), text) * scale);
    wcache_put(key, text, w);
    return w;
}

uint16_t display_text_width(const char *text, display_font_t font)
{
    return display_text_width_scaled(text, font, 1);
}

/* Uncached width for other tasks (Lua mr.text_w): same metrics as the AA
   renderer, including wide Korean/Cyrillic cells, and no shared cache race. */
uint16_t display_text_width_raw(const char *text, display_font_t font)
{
    if (!text || !*text) {
        return 0;
    }
    return aa_text_width(aa_font_of(font), text);
}

uint16_t display_draw_text_pct(int16_t x, int16_t y, const char *text,
                               display_font_t font, uint16_t fg, uint16_t bg,
                               display_datum_t datum, uint16_t pct)
{
    return display_draw_text_scaled(x, y, text, font, fg, bg, datum,
                                    pct_scale(pct));
}

uint16_t display_text_width_pct(const char *text, display_font_t font,
                                uint16_t pct)
{
    return display_text_width_scaled(text, font, pct_scale(pct));
}

uint16_t display_font_height(display_font_t font)
{
    if (!s_inited) {
        return 0;
    }
    return aa_font_of(font)->line_h;
}

esp_err_t display_draw_aa_mask(int16_t x, int16_t y, uint16_t w, uint16_t h,
                               const uint8_t *mask, uint16_t fg, uint16_t bg)
{
    ESP_RETURN_ON_FALSE(s_inited && mask && w && h, ESP_ERR_INVALID_ARG, TAG,
                        "bad mask");
    if (!display_owner_is_current()) {
        return ESP_ERR_INVALID_STATE;
    }
    const int rowbytes = ((int)w + 1) >> 1;
    for (int gy = 0; gy < (int)h; ++gy) {
        const uint8_t *row = mask + gy * rowbytes;
        for (int gx = 0; gx < (int)w; ++gx) {
            uint8_t byte = row[gx >> 1];
            unsigned a = (gx & 1) ? (byte & 0x0F) : (byte >> 4);
            if (a == 0) {
                continue;
            }
            aa_putpixel(x + gx, y + gy, blend565(bg, fg, a));
        }
    }
    display_mark_dirty(x, y, w, h);
    return ESP_OK;
}

esp_err_t display_set_backlight_level(uint8_t percent)
{
    return backlight_level(percent);
}

esp_err_t display_set_backlight(bool on)
{
    return backlight_level(on ? 100 : 0);
}
