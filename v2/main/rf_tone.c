/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.13 — [EXPERIMENTAL] internal RF/EMI coupled melody emitter.
 *
 * LEDC timer 1 / channel 1 generate the square-wave carrier on GPIO 11..14.
 * Each note's pitch (rf_note_t.hz) is applied as true on-off keying (AM): a
 * 1 MHz gptimer alarm fires every half audio period (rf_tone_ook_half_us)
 * and toggles the pad output enable (OEN_SEL=1, GPIO_ENABLE_REG[n]) in ISR
 * context, chopping the continuously running carrier into a 50% square wave
 * at the audio pitch. An AM/SW receiver envelope-detects that into the
 * requested tone instead of a flat beep. An esp_timer one-shot callback
 * advances the note durations, so Lua returns immediately.
 *
 * rf_tone_stop() and rf_tone_cleanup() stop the gptimer, stop LEDC and put
 * the pin back to high-impedance input. Not verified on hardware;
 * case-internal weak coupling experiment only.
 *
 * LEDC timer 0 / channel 0 belong to the display backlight PWM
 * (components/display/display.cpp BL_LEDC_TIMER / BL_LEDC_CHANNEL on
 * GPIO 38). Sharing them made ledc_stop() switch the backlight off, so the
 * two must never use the same LEDC timer or channel.
 */
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "driver/ledc.h"
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "hal/gpio_ll.h"
#include "esp_timer.h"
#include "esp_log.h"

#include "audio_stream.h"
#include "mic_input.h"
#include "rf_tone.h"

static const char *TAG = "rftone";

#define RF_LEDC_MODE  LEDC_LOW_SPEED_MODE
/* Keep clear of the backlight PWM (display.cpp: LEDC_TIMER_0/LEDC_CHANNEL_0). */
#define RF_LEDC_TIMER LEDC_TIMER_1
#define RF_LEDC_CH    LEDC_CHANNEL_1
#define RF_LEDC_SRC_HZ 80000000u     /* APB timer source clock */
#define RF_OOK_RES_HZ  1000000u      /* 1 us tick for the OOK gate alarm */

static SemaphoreHandle_t s_mtx;
static esp_timer_handle_t s_etimer;
static gptimer_handle_t s_gtimer;   /* OOK gate timer, kept until cleanup */
static bool s_gt_enabled;           /* gptimer is in the enabled state */
static bool s_active;        /* carrier configured and driving the pin */
static bool s_playing;       /* note sequence in progress */
static int  s_pin = -1;
static int  s_carrier;
static int  s_bits;
static rf_note_t s_notes[RF_TONE_MAX_NOTES];
static int  s_note_n;
static int  s_note_i;

/* Shared with the gptimer ISR: protected by the s_ook_mux spinlock. */
static portMUX_TYPE s_ook_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool s_ook_run;    /* alarm is toggling the pad output */
static volatile bool s_ook_on;     /* carrier currently driven on the pad */
static volatile int  s_ook_pin = -1;

static void rf_lock(void)
{
    if (!s_mtx) {
        s_mtx = xSemaphoreCreateMutex();
    }
    if (s_mtx) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
    }
}

static void rf_unlock(void)
{
    if (s_mtx) {
        xSemaphoreGive(s_mtx);
    }
}

static void rf_duty(bool carrier_on)
{
    if (!s_active) {
        return;
    }
    uint32_t duty = carrier_on ? (1u << (s_bits - 1)) : 0u;
    ledc_set_duty(RF_LEDC_MODE, RF_LEDC_CH, duty);
    ledc_update_duty(RF_LEDC_MODE, RF_LEDC_CH);
}

/* gptimer alarm callback (ISR, IRAM): flip the pad output enable so the
   LEDC carrier becomes a 50% square wave at the note pitch. Register-only,
   no log/malloc/lock: safe in ISR context. */
static bool IRAM_ATTR rf_ook_alarm_cb(gptimer_handle_t timer,
                                      const gptimer_alarm_event_data_t *edata,
                                      void *user_ctx)
{
    (void)timer;
    (void)edata;
    (void)user_ctx;
    portENTER_CRITICAL_ISR(&s_ook_mux);
    if (s_ook_run && s_ook_pin >= 0) {
        gpio_dev_t *hw = GPIO_LL_GET_HW(0);
        if (s_ook_on) {
            gpio_ll_output_disable(hw, (uint32_t)s_ook_pin);
        } else {
            gpio_ll_output_enable(hw, (uint32_t)s_ook_pin);
        }
        s_ook_on = !s_ook_on;
    }
    portEXIT_CRITICAL_ISR(&s_ook_mux);
    return false;
}

/* Drive (or release) the pad output enable. Never hold s_ook_mux while
   calling gptimer APIs (the alarm ISR takes timer->spinlock then s_ook_mux). */
static void rf_ook_gate(bool on)
{
    portENTER_CRITICAL(&s_ook_mux);
    if (s_ook_pin >= 0 && rf_tone_pin_allowed(s_ook_pin) && s_ook_on != on) {
        gpio_dev_t *hw = GPIO_LL_GET_HW(0);
        if (on) {
            gpio_ll_output_enable(hw, (uint32_t)s_ook_pin);
        } else {
            gpio_ll_output_disable(hw, (uint32_t)s_ook_pin);
        }
        s_ook_on = on;
    }
    portEXIT_CRITICAL(&s_ook_mux);
}

static void rf_hw_release_locked(void);

static bool rf_gtimer_ready_locked(void)
{
    if (s_gtimer) {
        return true;
    }
    gptimer_config_t gc = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = RF_OOK_RES_HZ,
    };
    if (gptimer_new_timer(&gc, &s_gtimer) != ESP_OK) {
        s_gtimer = NULL;
        return false;
    }
    gptimer_event_callbacks_t cbs = {
        .on_alarm = rf_ook_alarm_cb,
    };
    if (gptimer_register_event_callbacks(s_gtimer, &cbs, NULL) != ESP_OK) {
        gptimer_del_timer(s_gtimer);
        s_gtimer = NULL;
        return false;
    }
    s_gt_enabled = false;
    return true;
}

/* Stop the OOK alarm and leave the pad output off (carrier gated off).
   A late/stale ISR sees s_ook_run == false and does nothing. */
static void rf_ook_halt_locked(void)
{
    portENTER_CRITICAL(&s_ook_mux);
    s_ook_run = false;
    portEXIT_CRITICAL(&s_ook_mux);
    if (s_gtimer && s_gt_enabled) {
        gptimer_stop(s_gtimer);
    }
    rf_ook_gate(false);
}

/* Start (or restart) the OOK gate at the note pitch. hz == 0 is a rest:
   alarm stopped, output off. */
static void rf_ook_tone_locked(uint16_t hz)
{
    if (!s_active || !s_gtimer) {
        return;
    }
    uint32_t half = rf_tone_ook_half_us(hz);
    if (half == 0) {
        rf_ook_halt_locked();
        return;
    }
    portENTER_CRITICAL(&s_ook_mux);
    s_ook_run = false;
    portEXIT_CRITICAL(&s_ook_mux);
    if (s_gt_enabled) {
        gptimer_stop(s_gtimer);
    } else if (gptimer_enable(s_gtimer) != ESP_OK) {
        return;
    } else {
        s_gt_enabled = true;
    }
    gptimer_set_raw_count(s_gtimer, 0);
    gptimer_alarm_config_t ac = {
        .alarm_count = half,
        .reload_count = 0,
        .flags = { .auto_reload_on_alarm = 1 },
    };
    if (gptimer_set_alarm_action(s_gtimer, &ac) != ESP_OK) {
        return;
    }
    /* Every note begins with the carrier ON for its first half period. */
    rf_ook_gate(true);
    portENTER_CRITICAL(&s_ook_mux);
    s_ook_run = true;
    portEXIT_CRITICAL(&s_ook_mux);
    if (gptimer_start(s_gtimer) != ESP_OK) {
        rf_ook_halt_locked();
    }
}

/* Apply one note: pitched notes get the 50% carrier plus the OOK gate,
   a rest (hz 0) gates the carrier off completely. */
static void rf_note_start_locked(rf_note_t nt)
{
    if (nt.hz > 0) {
        rf_duty(true);
        rf_ook_tone_locked(nt.hz);
    } else {
        rf_duty(false);
        rf_ook_halt_locked();
    }
}

/* esp_timer callback (timer task context, not ISR): advance the melody. */
static void rf_note_cb(void *arg)
{
    (void)arg;
    rf_lock();
    if (!s_active || !s_playing) {
        rf_unlock();
        return;
    }
    if (s_note_i >= s_note_n) {
        /* Melody finished: gate off and release the pin entirely (LEDC stop,
           GPIO back to input) so nothing keeps driving it. */
        s_playing = false;
        rf_hw_release_locked();
        rf_unlock();
        return;
    }
    rf_note_t nt = s_notes[s_note_i++];
    rf_note_start_locked(nt);
    if (s_etimer) {
        esp_timer_start_once(s_etimer, (uint64_t)nt.ms * 1000u);
    }
    rf_unlock();
}

static void rf_hw_release_locked(void)
{
    if (s_etimer) {
        esp_timer_stop(s_etimer);
    }
    s_playing = false;
    rf_ook_halt_locked();
    if (s_gtimer && s_gt_enabled) {
        gptimer_disable(s_gtimer);
        s_gt_enabled = false;
    }
    if (s_active) {
        ledc_set_duty(RF_LEDC_MODE, RF_LEDC_CH, 0);
        ledc_update_duty(RF_LEDC_MODE, RF_LEDC_CH);
        ledc_stop(RF_LEDC_MODE, RF_LEDC_CH, 0);
        /* Restore only the RF carrier pins (11..14); never touch the
           backlight pin (GPIO 38) even if s_pin were somehow stale. */
        if (s_pin >= 0 && rf_tone_pin_allowed(s_pin)) {
            gpio_config_t io = {
                .pin_bit_mask = 1ULL << s_pin,
                .mode = GPIO_MODE_INPUT,
                .pull_up_en = GPIO_PULLUP_DISABLE,
                .pull_down_en = GPIO_PULLDOWN_DISABLE,
                .intr_type = GPIO_INTR_DISABLE,
            };
            gpio_config(&io);
        }
        s_active = false;
        s_pin = -1;
    }
    portENTER_CRITICAL(&s_ook_mux);
    s_ook_run = false;
    s_ook_on = false;
    s_ook_pin = -1;
    portEXIT_CRITICAL(&s_ook_mux);
    s_bits = 0;
    s_carrier = 0;
}

static bool rf_prepare_locked(int pin, uint32_t carrier, char *err, size_t n)
{
    if (!rf_tone_pin_allowed(pin)) {
        snprintf(err, n, "pin must be 11..14");
        return false;
    }
    if (audio_stream_pin_busy(pin)) {
        snprintf(err, n, "GPIO %d is used by I2S TX", pin);
        return false;
    }
    if (mic_input_pin_busy(pin)) {
        snprintf(err, n, "GPIO %d is used by I2S mic", pin);
        return false;
    }
    uint32_t c = rf_tone_carrier_default(carrier);
    if (!rf_tone_carrier_ok(c)) {
        snprintf(err, n, "carrier %lu Hz out of range",
                 (unsigned long)c);
        return false;
    }
    if (s_active && s_pin != pin) {
        snprintf(err, n, "busy on GPIO %d", s_pin);
        return false;
    }
    int bits = rf_tone_duty_bits(c, RF_LEDC_SRC_HZ);
    if (bits < 1) {
        snprintf(err, n, "carrier %lu Hz unsupported", (unsigned long)c);
        return false;
    }
    if (s_active && s_carrier == (int)c && s_bits == bits) {
        return true;                /* keep the running carrier */
    }
    if (s_active) {
        /* Same pin, new carrier: stop cleanly, then re-open below. */
        rf_hw_release_locked();
    }
    if (!s_etimer) {
        esp_timer_create_args_t ea = {
            .callback = rf_note_cb,
            .arg = NULL,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "rftone",
        };
        if (esp_timer_create(&ea, &s_etimer) != ESP_OK) {
            snprintf(err, n, "timer create failed");
            return false;
        }
    }
    if (!rf_gtimer_ready_locked()) {
        snprintf(err, n, "gptimer create failed");
        rf_hw_release_locked();
        return false;
    }
    ledc_timer_config_t tc = {
        .speed_mode = RF_LEDC_MODE,
        .duty_resolution = (ledc_timer_bit_t)bits,
        .timer_num = RF_LEDC_TIMER,
        .freq_hz = c,
        .clk_cfg = LEDC_USE_APB_CLK,
    };
    esp_err_t e = ledc_timer_config(&tc);
    if (e != ESP_OK) {
        snprintf(err, n, "ledc timer %d", (int)e);
        rf_hw_release_locked();
        return false;
    }
    ledc_channel_config_t cc = {
        .gpio_num = pin,
        .speed_mode = RF_LEDC_MODE,
        .channel = RF_LEDC_CH,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = RF_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
        .sleep_mode = LEDC_SLEEP_MODE_NO_ALIVE_NO_PD,
        .flags = { .output_invert = 0 },
    };
    e = ledc_channel_config(&cc);
    if (e != ESP_OK) {
        snprintf(err, n, "ledc channel %d", (int)e);
        rf_hw_release_locked();
        return false;
    }
    /* OEN_SEL=1: the pad output enable comes from GPIO_ENABLE_REG[n], not
       the peripheral OE, so the OOK ISR can key the LEDC carrier with one
       W1TS/W1TC register write without disturbing the LEDC routing. */
    gpio_dev_t *hw = GPIO_LL_GET_HW(0);
    gpio_ll_set_output_enable_ctrl(hw, (uint8_t)pin, false, false);
    gpio_ll_output_disable(hw, (uint32_t)pin);
    portENTER_CRITICAL(&s_ook_mux);
    s_ook_pin = pin;
    s_ook_on = false;
    s_ook_run = false;
    portEXIT_CRITICAL(&s_ook_mux);
    s_active = true;
    s_pin = pin;
    s_carrier = (int)c;
    s_bits = bits;
    ESP_LOGI(TAG, "carrier %lu Hz on GPIO %d (%d-bit duty)",
             (unsigned long)c, pin, bits);
    return true;
}

bool rf_tone_play(const rf_note_t *notes, int n, int pin, uint32_t carrier_hz,
                  char *err, size_t nerr)
{
    if (!rf_notes_ok(notes, n)) {
        if (err && nerr) {
            snprintf(err, nerr, "bad notes");
        }
        return false;
    }
    rf_lock();
    bool ok = rf_prepare_locked(pin, carrier_hz, err, nerr);
    if (ok) {
        memcpy(s_notes, notes, (size_t)n * sizeof(notes[0]));
        s_note_n = n;
        s_note_i = 0;
        s_playing = true;
        if (s_etimer) {
            esp_timer_stop(s_etimer);       /* restart any previous sequence */
        }
        /* First note starts right away; the rest chain from the callback. */
        rf_note_t first = s_notes[s_note_i++];
        rf_note_start_locked(first);
        if (s_etimer) {
            esp_timer_start_once(s_etimer, (uint64_t)first.ms * 1000u);
        }
        ESP_LOGI(TAG, "play %d notes on GPIO %d", n, pin);
    }
    rf_unlock();
    return ok;
}

bool rf_tone_tone(uint16_t hz, uint16_t ms, int pin, uint32_t carrier_hz,
                  char *err, size_t n)
{
    if (!rf_note_ok(hz, ms)) {
        if (err && n) {
            snprintf(err, n, "bad tone");
        }
        return false;
    }
    rf_note_t nt;
    nt.hz = hz;
    nt.ms = ms;
    return rf_tone_play(&nt, 1, pin, carrier_hz, err, n);
}

void rf_tone_stop(void)
{
    rf_lock();
    rf_hw_release_locked();
    rf_unlock();
}

void rf_tone_cleanup(void)
{
    rf_tone_stop();
    /* Delete the timers outside the lock: esp_timer_delete waits for a
       running callback, and the callback takes this same lock. s_active
       is already false, so a late callback returns immediately. */
    esp_timer_handle_t t = NULL;
    gptimer_handle_t g = NULL;
    rf_lock();
    t = s_etimer;
    s_etimer = NULL;
    if (s_gtimer) {
        if (s_gt_enabled) {
            gptimer_stop(s_gtimer);
            gptimer_disable(s_gtimer);
            s_gt_enabled = false;
        }
        g = s_gtimer;
        s_gtimer = NULL;
    }
    rf_unlock();
    if (t) {
        esp_timer_delete(t);
    }
    if (g) {
        gptimer_del_timer(g);
    }
}

bool rf_tone_pin_busy(int pin)
{
    bool busy;
    rf_lock();
    busy = s_active && s_pin == pin;
    rf_unlock();
    return busy;
}

bool rf_tone_active(void)
{
    bool on;
    rf_lock();
    on = s_active;
    rf_unlock();
    return on;
}

int rf_tone_active_pin(void)
{
    int pin;
    rf_lock();
    pin = s_active ? s_pin : -1;
    rf_unlock();
    return pin;
}

int rf_tone_free_pin(void)
{
    for (int pin = RF_TONE_PIN_FIRST; pin <= RF_TONE_PIN_LAST; ++pin) {
        if (rf_tone_pin_busy(pin)) {
            continue;
        }
        if (audio_stream_pin_busy(pin)) {
            continue;
        }
        if (mic_input_pin_busy(pin)) {
            continue;
        }
        return pin;
    }
    return -1;
}
