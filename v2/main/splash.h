/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * 부팅 스플래시 화면.
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 디스플레이 초기화 직후 호출. 스플래시를 그린다. */
void splash_show(void);

/** @brief 이번 소프트 리셋(esp_restart) 부팅만 Clover-Fox 스플래시를 건너뛰게
 *  표시한다 (RTC_NOINIT 원샷 토큰). 다음 splash_show()가 즉시 소비·해제한다.
 *  공장초기화·복구 재부팅 등 펌웨어 내부의 의도적 재시작 직전에 호출. */
void splash_mark_skip_next_boot(void);

/** @brief FoxClover 2.2.10: replay the 60 fps Clover-Fox splash on demand
 *  (hidden menu preview). Safe on a running radio; returns when finished. */
void splash_replay_cfox(void);

/** @brief 스플래시 중 인코더 클릭을 감지해 복구 메뉴를 띄운다.
 *  계속/공장초기화(NVS 삭제 후 재부팅) 선택 가능. */
void splash_service_input(void);

/** @brief FoxClover 2.2.13: true when the boot RECOVERY menu ended with
 *  CONTINUE BOOT (consumes the flag). Used to skip the boot auto-run add-on
 *  for this boot only. */
bool splash_take_recovery_continue(void);

/** @brief 부팅 진행 단계 (label: 화면에 표시할 단계 이름) */
void splash_progress(const char *label, int pct);

#ifdef __cplusplus
}
#endif
