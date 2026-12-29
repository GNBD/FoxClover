/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * EiBi schedule record and module interfaces.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "eibi_format.h"

esp_err_t eibi_fs_mount(void);
bool eibi_available(void);
bool eibi_parse_line(char *line, eibi_rec_t *out);
void eibi_task(void *arg);
void eibi_download_start(void);
int eibi_lookup(uint16_t freq, int64_t utc, char *out, size_t n);
int eibi_lookup_entries(uint16_t freq, int64_t utc, eibi_entry_t *out, int max);
int64_t eibi_utc_now(void);
void eibi_refresh(void);
void eibi_prefill_boot(void);
int eibi_record_count(void);
bool eibi_read_record(int idx, eibi_rec_t *out);
void open_eibi_app(void);
void open_eibi_view(void);
void open_eibi_confirm(void);
void eibi_app_action(void);

/* 마지막 다운로드 실패 사유 (EIBI_FAIL_*) — main.c 토스트용 */
int  eibi_fail_code(void);
int  eibi_fail_http(void);
/* 짧은 문자열 ("NO NET", "HTTP 404", "TIMEOUT" ...) */
void eibi_fail_msg(char *out, size_t n);
/* 구버전(헤더 버전/레코드 크기 불일치) DB 가 /flash/eibi.bin 에 남아 있음 */
bool eibi_db_old(void);
