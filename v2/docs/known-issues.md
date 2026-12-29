# 알려진 문제 / 안정화 체크리스트

상태: `[x]` 완료, `[ ]` 남음. 심각도 높음부터.

## 높음 (안정성 직결)
- [ ] **내부 RAM 병목** — Wi-Fi + BLE 동시 구동 시 내부 RAM 이 빠듯하다.
      PSRAM(8MB)은 여유. 디코더를 빌드에서 제거해 전역/정적 사용량은 줄었다.
      대책: 소비처별 예산표, 웹 스택/버퍼 재점검(실기 heap 로그로 확인).
- [ ] **UI 빠른 갱신 깨짐** — RSSI/SNR/볼륨/밝기 빠른 변경 시 해당 부위 깨짐.
      dirty 영역 전체 전송으로 바뀐 뒤 실기 재확인 필요.
- [ ] **recovery 파티션 overflow** — 앱 > recovery(0x1a0000). 복구 이미지에
      들어가지 않는다(앱 전체 설치는 파티션 순서대로 app0 만 기록).

## 중간
- [ ] **실기 미검증 항목 (v2-renewal)** — 320x170 레이아웃 좌표/상단바/3x2
      그리드/날씨 부분 갱신/`.layout` 적용은 호스트 검증·코드 확인만 된 상태다.
      실기 캡처로 확인이 필요하다.
- [ ] **데이터 경로 잘림** — web.c SSID/pass 복사, flashfs 경로 등 일부 snprintf
      잘림 경고(안전 절단).
- [ ] **coredump 분석 절차** — `idf.py coredump-info -p COM7` 사용법/스크립트.
- [ ] **태스크 스택 예산** — trace facility 로 low-stack 경고 관찰 후 조정.

## 낮음
- [ ] 대형 파일 분할(web.c 등), 전역 상태 정리.
- [ ] 표시용 truncation 경고 정리.
- [x] 1bpp 표시 폰트 → 4bpp 안티앨리어싱 폰트/아이콘 교체(Phase 2).

## 완료
- [x] fit_text 무한루프 + UTF-8 경계 절단 + 잘림 시 `..` 꼬리
- [x] 그리기 소유권 경합(화면 깨짐)
- [x] 애니메이션 중 입력 깨짐
- [x] Wi-Fi 스캔/연결(BLE 내부 RAM 선점 → PSRAM 이동)
- [x] 언어팩 로더(out(k,v) 버그, 러시아어), 팩 없음/손상 시 English 폴백
- [x] 애드온 실행 즉시 재부팅(PSRAM 태스크 스택 → 내부 RAM 12 KB/10 KB)
- [x] 애드온 진입 전 BLE/Wi-Fi 정리 대기(50 ms)
- [x] 애드온 Lua 힙 PSRAM 전용 + 512 KiB 상한(내부 RAM 폴백 제거)
- [x] 애드온 오류 종료 시 라디오 복귀 후 사유 토스트 표시
- [x] Wi-Fi RX 버퍼 회귀(6/16/BA 6/OOSEQ 4), httpd 스택 8 KB
- [x] 상단 `SAVE` 표시 복구, 하단 `SM` 알약 FM 값
- [x] 단일 Slate 다크 테마(토큰) + 상단바 전 화면 고정
- [x] 3x2 설정 그리드 + Pro/RF 전용 화면 + About 도형 마크
- [x] .layout 파일을 Files 에서 바로 적용 + ui_custom 좌표 클램프
- [x] CPU 기본 160 MHz(80/160/240), AGC 기본 AUTO 재확인
- [x] 노이즈: EiBi 주기 전체 재그림 제거(내용 변경 시만), 목록 200ms 재그림
      제거, 주파수 변경 부분 갱신, 날씨 애니메이션 아이콘 영역만
- [x] 날씨 레이아웃 겹침 수정(온도/세부값/하단 카드/꼬리), 파싱 실패 시 이전
      값 잔존 제거
- [x] 디지털 디코더(CW/RTTY/PSK31/SSTV/FT8/FT4/WSPR/JS8/Olivia) 빌드·소스 제거
- [x] 내장 OTA 없음(app_update 의존성 제거)
- [x] 크래시 오류 화면 + coredump + WDT panic
- [x] 힙/스택 계측(health 확장, low-stack 경고)
- [x] .bak 파일 제거
- [x] 언어 전환 잔상(토스트가 옛 화면 배경을 캡처해 복원) 근본 수정 +
      `ui_invalidate()` 중앙 전환 초기화(모든 팝업/픽커 복귀)
- [x] 4bpp AA 폰트(TINY/SMALL/LARGE/HERO, Latin-1 포함, CJK 셀 같은 줄 상자로
      리샘플) + 28x28 2레이어 AA 메뉴 아이콘
- [x] 메인 화면 하이브리드(읽기 전용): 상태 알약 + 큰 HERO 주파수 + AFC 알약 +
      RDS/EiBi 줄 + 얇은 RSSI/SNR 막대 + 눈금 자 + `Press: Menu · Hold: Quick`
- [x] 짧게=3x2 메뉴 / 길게=세로 퀵 리스트, Files 타일 바로 파일 목록 + 항목
      동작 시트(Run/Apply/View, Rename, Delete 확인, Back), New folder 유지
- [x] Splash/About 표시 이름 FoxClover (클로버+여우귀 도형 아래)
- [x] Lua PSRAM 할당기 Lua 5.4 계약(ptr==NULL 의 osize=타입 태그) 수정 —
      512 KiB 상한 누수(과소 계산) 제거
- [x] `.layout` 16 KiB 초과/0 바이트 파일 거부(`LAYOUT TOO BIG`, read cap 축소)
- [x] CPU 클럭 마이그레이션 정리(저장값 0/알 수 없는 값 -> 160, 80/160/240 유지)
