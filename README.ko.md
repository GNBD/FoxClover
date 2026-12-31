<p align="center">
  <img src="docs/images/banner.png" alt="FoxClover — 순수한 청취와 DX를 위한 차분한 미니멀 포켓 라디오 OS" width="100%">
</p>

<p align="center">
  <a href="README.md">English</a> · <b>한국어</b>
</p>

<p align="center">
  <a href="https://github.com/GNBD/FoxClover/blob/main/v2/prebuilt/README.md"><img src="https://img.shields.io/badge/Version-2.2.9-BAACF0?style=flat-square&amp;labelColor=152130" alt="Version 2.2.9"></a>
  <img src="https://img.shields.io/badge/ESP32--S3-N16R8-66C973?style=flat-square&amp;labelColor=152130" alt="ESP32-S3 N16R8">
  <img src="https://img.shields.io/badge/SI4732-receiver-66C973?style=flat-square&amp;labelColor=152130" alt="SI4732 receiver">
  <img src="https://img.shields.io/badge/ESP--IDF-v5.5.2-BAACF0?style=flat-square&amp;labelColor=152130" alt="ESP-IDF v5.5.2">
  <a href="https://github.com/GNBD/FoxClover/blob/main/LICENSE"><img src="https://img.shields.io/badge/License-MIT-66C973?style=flat-square&amp;labelColor=152130" alt="License MIT"></a>
  <img src="https://img.shields.io/badge/Build-261231114415-BAACF0?style=flat-square&amp;labelColor=152130" alt="Build 261231114415">
</p>

<p align="center">
  <sub>ATS-Mini 포켓 라디오 펌웨어 · ESP32-S3 N16R8 + SI4732 · 320×170 · AM / FM / LW / SW · SSB · RDS</sub>
</p>

## FoxClover 소개

FoxClover는 CW, RTTY, PSK31, SSTV, FT8 같은 디지털 텍스트 디코더를 한 펌웨어에 모두 넣는 시도에서 출발했습니다. 320×170 작은 포켓 라디오에서는 결과가 지저분하고 어중간했고, 그래서 반쯤 동작하는 디코더를 얹어 두기보다 손을 떼는 쪽을 택했습니다. 지금은 라디오를 들 때 실제로 중요한 것에 집중합니다 — **순수한 청취, 깔끔한 수신, 눈이 편한 다크 테마, 빠르고 부드러운 전환, 작은 화면에 맞는 실용적인 DX 도구.**

아무것도 버리지 않았습니다. 예전 `miniradio` 라인(v1.2.33, 디코더 포함)은 [`miniradio-last`](https://github.com/GNBD/FoxClover/tree/miniradio-last) 브랜치에 그대로 보존되어 있고, v1.2.33 릴리스도 손대지 않았습니다. FoxClover는 `main`의 [`v2/`](https://github.com/GNBD/FoxClover/tree/main/v2)에 있습니다.

> **아직 초반이에요:** FoxClover는 아직 초기 단계라 방향이 완전히 잡히지 않았어요. 포켓 라디오에 진짜 필요한 기능들을 하나씩 모색하면서 꾸준히 추가해 나가려 합니다. 아이디어나 피드백은 언제든 Issues로 편하게 남겨 주세요.

이름이 왜 **FoxClover**냐고요? 그냥 여우랑 네잎클로버를 좋아해서예요.

## 2.2.9 새 소식

- **내부 UI 움직임을 더 매끄럽게 (최소 수술 변경, Animations 토글 존중)** — 메뉴 전환 슬라이드(`ANIM_TO_RADIO`, `ANIM_FORWARD`, `ANIM_BACK`)를 시간 기반으로 바꿨습니다. `anim_tick()`이 `esp_timer_get_time()`을 읽어 절대 경과 시간으로 위치를 계산하고(새 순수 헤더 `ui/ui_motion.h`의 `anim_time_t()` / `anim_ease()`), 17 ms 슬롯 11개(총 187 ms)에 이즈아웃 큐빅 곡선을 씁니다. 프레임을 건너뛰거나 늦어도 애니메이션이 늘어지지 않고 마지막 프레임은 항상 정확히 `p = 1000`입니다. 프레임마다 실제로 바뀐 행만 표시하고(`ANIM_TO_RADIO`·`ANIM_FORWARD`는 `display_clear_dirty()` + `display_mark_dirty()` 스트립, 모든 행이 움직이는 `ANIM_BACK`은 전체 무효화), `anim_cancel()`은 슬라이드 오프셋·스트립 커서·표시 클립을 모두 되돌립니다. `main.c`는 `anim_busy()`인 동안에만 루프 지연을 1 ms로 줄입니다(유휴 주기·전력 동작은 그대로). Animations를 끄면 모든 전환이 즉시 전환입니다. 라디오 화면의 RSSI/SNR 막대에는 아주 작은 Q8 고정소수점 저역 통과(`int16_t` 2개, 4 B)를 둬 RSQ 샘플 사이에도 부드럽게 미끄러지고, 첫 샘플·밴드/주파수/모드 변경·RSQ 없음·Animations 꺼짐에서는 즉시 목표값으로 스냅해 동조가 굼뜨지 않습니다. 가벼운 `ui_dx_meter_tick()`이 표시 값이 바뀔 때만 미터 두 줄(y 120..139)만 다시 그립니다. 선택 커서·슬라이더 노브 미끄러짐과 카테고리 행 포커스 애니메이션은 의도적으로 넣지 않았습니다(그 화면들은 한 번 돌릴 때마다 행/페이지 전체를 다시 그려서 부분 미끄러짐은 깜빡임·잔상 위험이 있습니다).
- **빌드 통계** — 빌드 `261231114415`; `foxclover.bin` 2,478,336 B(2.2.8 대비 +880 B), app0 여유 1,191,680 B(`0x122F00`); `.dram0.bss` 118,048 B(+40 B), `.dram0.data` 24,184 B(±0 B), `.rtc_noinit` 4 B(±0 B); `sdkconfig` 변경 없음; Secure Boot / Flash Encryption / eFuse 꺼짐; `LUA_32BITS=1`; 새 호스트 테스트 `test_v229.py`.

## 2.2.8 새 소식

- **클로버-여우 부팅 스플래시 60 fps 최적화 + 전파 아크 완전 페이드아웃** — 같은 1.62초 애니메이션을 이제 60 fps 슬롯(`CFOX_FPS 60`, `esp_timer_get_time()` 기준, 늦은 슬롯은 건너뜀, 버튼은 매 프레임 확인)으로 돌리고 기존 PSRAM 디스플레이 스프라이트(swap565)에 바로 그립니다. 매 프레임 54,400픽셀 전체를 `bg → fb` 복사 + 바이트 스왑 복사하던 경로가 사라졌습니다. 정지한 레이어는 배경 버퍼에 한 번만 굽습니다 — 45×45 잎 레이어는 505 ms부터 `(색, 알파)` 패치로, 줄기는 560 ms, 빌드 번호는 760 ms, 엠블럼(귀+잎+코어) 전체는 1220 ms, 워드마크는 1300 ms — 그리고 시간 t에 살아 있는 레이어의 dirty 사각형만 복사·드로잉·전송합니다(`display_mark_dirty()` + `display_flush()`, 화면의 평균 32 %만 전송). `fx_draw_arcs()`는 이제 픽셀마다 `atan2f`·`cosf`·`sinf`·`sqrtf`를 부르지 않고(행별 원호 셸 + `tan(반각)` 쐐기 판정, 스캔 창은 기존과 동일), 삼각형 SDF 가장자리 상수는 밖으로 빼고, 줄기는 픽셀당 `sqrtf` 한 번(제곱거리 최솟값), 픽셀별 나눗셈은 도형당 한 번의 역수 곱으로 바꿨고, 뜨거운 헬퍼는 강제 인라인했으며, 워드마크·빌드 번호는 같은 AA 폰트에서 한 번만 뽑아 둔 희소 글리프 캐시로 그립니다. **안쪽·바깥쪽 전파 아크 둘 다 `FX_T_ARC1`까지 완전히 0.0으로 사라집니다**(바깥쪽 `smoothstep(0,0.14,u) * (1 - smoothstep(0.42,0.98,u))`), 그래서 마지막 정지 화면은 남는 아크 없이 깔끔한 클로버-여우 엠블럼 + `FoxClover` 워드마크 + 빌드 번호입니다. 2.2.7 수식과의 픽셀 일치 검증: 98개 슬롯(533만 픽셀) 전부 차이 0, dirty 사각형 밖 쓰기 0. 실기 FPS는 시리얼 로그 `splash: cfox splash: <frames> frames in <ms> ms (<fps> fps)`로 바로 읽을 수 있습니다. 2.2.7 규칙(DBFM `ESP_RST_SW` + 원샷 스킵 토큰, 복구 메뉴, 그 밖의 동작)은 그대로입니다.
- **빌드 통계** — 빌드 `261231112936`; `foxclover.bin` 2,477,456 B(2.2.7 대비 +7,264 B), app0 여유 1,192,560 B(`0x123270`); `.dram0.bss` 118,008 B(±0 B), `.dram0.data` 24,184 B(±0 B), `.rtc_noinit` 4 B(±0 B); `sdkconfig` 변경 없음; Secure Boot / Flash Encryption / eFuse 꺼짐; `LUA_32BITS=1`; 새 호스트 테스트 `test_v228.py`.

## 2.2.7 새 소식

- **DBFM 체인 부팅 스플래시 핫픽스** — DBFM(`ats-mini-dualboot`)은 `esp_restart()`로 FoxClover를 체인 부팅하기 때문에 정상 DBFM 부팅이 항상 `ESP_RST_SW`(3)로 들어오는데, 2.2.6이 이를 거부해 클로버-여우 스플래시가 안 떴습니다. 2.2.7은 `ESP_RST_SW`를 허용하고, 무조건 `SW` 거부 대신 **원샷 `RTC_NOINIT` 스킵 토큰**(`SPLASH_SKIP_MAGIC 0x4658534B`, RTC 슬로우 메모리 4 B, DRAM `.bss` 0 B)을 씁니다. `v2/main/`의 유일한 `esp_restart()` 호출 지점(공장초기화·복구 재부팅) 바로 앞에서 `splash_mark_skip_next_boot()`를 부르고, 첫 `splash_show()`가 토큰을 읽자마자 지웁니다. 그래서 정상 DBFM 부팅에서는 매번 클로버-여우 애니메이션이 나오고, 공장초기화 / 셋업 종료 / 복구 재부팅 / 크래시 덤프는 기존 워드마크 스플래시를 유지합니다. 오류 리셋 사유(`PANIC`, `INT_WDT`, `TASK_WDT`, `WDT`, `BROWNOUT`, `SDIO`, `USB`, `JTAG`, `EFUSE`, `PWR_GLITCH`, `CPU_LOCKUP`, `UNKNOWN`)는 모두 워드마크 스플래시입니다. `display_init()`의 PSRAM 스프라이트 생성도 다시 확인했고(스플래시 전에 생성 완료), `splash_fox.h`는 손대지 않았습니다.
- **빌드 통계** — 빌드 `261231105957`; `foxclover.bin` 2,470,192 B(2.2.6 대비 +48 B), app0 여유 1,199,824 B(`0x124ED0`); `.dram0.bss` 118,008 B(±0 B), `.dram0.data` 24,184 B(±0 B), `.rtc_noinit` +4 B; `sdkconfig` 변경 없음; Secure Boot / Flash Encryption / eFuse 꺼짐; `LUA_32BITS=1`; 새 호스트 테스트 `test_v227.py`.

## 2.2.6 새 소식

- **클로버-여우 애니메이션 부팅 스플래시 (정상 콜드 부팅 전용)** — 약 1.6초짜리 320×170 애니메이션을 순수 안티에일리어싱 SDF 수식으로 그립니다. 네잎클로버가 시차를 두고 톡 터지듯 피어나고(`ease_out_back`, `#9CF5C2` 안쪽 하이라이트), 위쪽 잎 뒤에서 납작하고 넓은 라벤더 여우 귀가 솟아올라 작게 흔들리며, 좌우 대칭 전파 아크(안쪽 `#EEE4FF`, 바깥쪽 `#9CF5C2`)가 퍼지고, **`Fox`**(`#B698F8`) + **`Clover`**(`#37C978`) 두 색 워드마크가 살짝 올라오며 페이드 인(`DISPLAY_FONT_LARGE` 글리프), 맨 아래엔 차분한 빌드 번호(`y=152`). `esp_timer_get_time()` 기준 30 fps로 박자를 맞추고(늦은 프레임은 건너뛰어 부팅 시간을 늘이지 않음) 기존 PSRAM 디스플레이 스프라이트로 내보내며, 임시 PSRAM 버퍼 두 개는 스플래시가 끝나기 전에 해제합니다. `splash_policy.h`로 정상 부팅(`POWERON`, `EXT`, 슬립 타이머 `DEEPSLEEP`; 2.2.7은 DBFM의 `SW` 체인 부팅도 원샷 스킵 토큰과 함께 허용)에만 띄우고, 패닉/워치독/브라운아웃/SDIO/USB/복구/공장초기화/셋업 종료/크래시 덤프 재시작은 모두 기존 워드마크 와이프 스플래시를 씁니다. 애니메이션 중 엔코더를 눌러도 `RECOVERY` 메뉴가 그대로 열립니다.
- **Weather `LOCATIONS` 페이지 이탈 수정** — 4번째 페이지에서 엔코더가 목록 안만 맴돌던 문제를 고쳤습니다. 마지막 행에서 더 돌리면 `NOW`로, 첫 행에서 뒤로 돌리면 `SPACE / DX`로 나가며(우주날씨 갱신도 다시 요청), `SPACE / DX`에서 진입하면 0번 행부터, `NOW`에서 진입하면 저장 도시의 마지막 행이 보이도록 스크롤된 상태로 시작합니다. 저장 도시 0·1·10개 모두 동일(`weather_nav.h`).
- **Web Login 기본 계정 안내** — System 탭의 **Require login** 스위치 바로 아래에 작은 회색 글씨로 `Default: admin / 12345678` 안내를 추가했습니다(정적 텍스트, RAM 0 B, 좁은 모바일 폭에서도 줄바꿈).
- **빌드 통계** — 빌드 `261231104214`; `foxclover.bin` 2,470,144 B(2.2.5 대비 +6,864 B), app0 여유 1,199,872 B(`0x124F00`); `.dram0.bss` 118,008 B(+16 B), `.dram0.data` 24,184 B(±0 B); `sdkconfig` 변경 없음; Secure Boot / Flash Encryption / eFuse 꺼짐; `LUA_32BITS=1`; 새 호스트 테스트 `test_v226.py`.

## 2.2.5 새 소식

- **웹 UI (펌웨어 내장)** — Radio 탭에 밴드 칩 버튼 14개(`/api/cmd?band=0..13`, `/api/status` 의 `bands` 로 그리고 현재 밴드 강조)를 추가했고, System 탭의 **Require login** 스위치는 페이지를 새로 고쳐도 저장된 상태(`/api/status` 의 `web_auth`)를 그대로 보여 줍니다.
- **비치명 전체 화면 오류(`HMI_ERROR`)** — 오류로 끝난 애드온이 39자에서 잘리는 0.6초 토스트로 사라지지 않습니다. 라디오 소리는 그대로 나오고, 검은 배경·빨간 머리글의 전체 화면 오류가 메시지 전체(최대 160 B, 6줄 줄바꿈)를 보여 주며 새 버튼 입력으로만 닫힙니다. 부팅 크래시 보고 화면은 그대로입니다.
- **애드온별 격리 저장소 (`mr.store_get` / `mr.store_set`)** — Root 없이 문자열·숫자·불리언(값 `nil` 은 삭제)을 `/flash/addons/.data/<파일명>.kv` 에 보관합니다. 애드온당 4096 B, 키 32 B, 값 256 B. 실행 중에는 PSRAM 에만 두고, 바뀐 게 있을 때만 종료 시 한 번 플래시에 씁니다.
- **화면 명령 큐·동기 flush** — 큐를 512 → 2048 명령, 8,192 → 16,384 글자(둘 다 PSRAM)로 키웠고, `mr.disp_dropped()` 와 `mr.flush(true)`(패널 전송 완료까지 최대 150 ms 대기)를 추가했습니다.
- **오디오 스트림 안전성** — `audio_stream.c` 가 8 KiB 스택 위에 9,216 B `int32 tmp[]` 를 잡던 문제와 스테레오에서 샘플이 깨지던 문제를 고쳐 `pcm[]` 안에서 제자리로 볼륨을 곱합니다. `mr.i2s_setup` 은 Root 전용이 됐습니다.
- **Weather 4페이지** — `NOW`(아이콘·현재 기온·`FEELS`/`HUM`/`WND`/`hPa` 카드·`PM2.5 est`/`PM10 est`), `7-DAY`(강수확률 %), `SPACE / DX`(캐시된 SFI·Kp·R·S·G), `LOCATIONS`(위치 설정이 비어 있거나 `AUTO` 면 배경에서 키 없는 IP 자동 위치 감지, 새 NVS 키 `wxlist` 에 최대 10곳 저장, 오프라인 시 서울 기본값; 저장해 둔 `weather_location` 은 덮어쓰지 않음). `mr.get_location()` 과 `Where?` 는 해석된 지명(`Korea, Busan` 형식)을 보여 줍니다.
- **`Where?` 개편** — 전폭 308×104 지도와 2줄 정보 바: 방송국 이름 + km/BRG, `RX Country, City > TX Country, Place`(RODATA ITU→국가 표), 자리가 되면 SFI/Kp.
- **Quick 메뉴 `Seek`** — 12번째 항목(비트 11). 기존 11개 전부 켬(`0x07FF`)은 `0x0FFF` 로 자동 이전되고 일부만 켠 마스크는 그대로입니다.
- **문서** — `v2/docs/lua-api.md` 와 애드온 가이드에 새 API, Lua 5.4.7 `LUA_32BITS=1` 수학 함수 주의(`math.atan2` 대신 `math.atan(y, x)`, `pow`/`cosh`/`sinh`/`tanh` 없음), `mr.millis()` 로 만드는 350 ms 더블 클릭 예제(네이티브 `double` 없음, 클릭 즉시 반응 유지)를 추가했습니다.

## 2.2.4 새 소식

- **Wi-Fi 연결 대기 수정 (치명)** — Get Add-ons, `-- @wifi` 애드온, `mr.wifi_on()` 이 연결 직후 ~20 ms 만에 지워지는 일회성 got-ip 토스트 플래그를 보지 않고 실제 STA 연결 상태(`s_sta_connected`)를 기다립니다. 연결 직후 바로 타임아웃되던 다운로드·애드온 네트워크 호출이 정상 동작합니다.
- **Get Add-ons 안정화** — 저장 목록이 비어 있어도 단독 설정 SSID 를 버리지 않습니다. Get Add-ons 화면에서 올린 Wi-Fi STA 는 목록 탐색과 여러 항목 설치 동안 유지되고 화면을 나갈 때만 꺼지며, 같은 오류 문구가 두 번 속겨 찍히지 않습니다.
- **신뢰 목록 보강** — 사용자가 고친 내장 애드온은 업그레이드 때 자동 신뢰되지 않고(내장 원본과 바이트 단위로 같은 파일만 등록), `.trust` 처리 함수는 PSRAM 버퍼·명시적 NUL 종결·범위 검사를 씁니다.
- **새 기능 없음**: 2.2.3 애드온 점검에서 나온 버그 5건만 수술적으로 수정했습니다. `.bss` 내부 RAM 증가 0 B, `sdkconfig` 변경 없음.

## 2.2.3 새 소식

- **내장 Fox 애드온 6종** — 예전 시작용 스크립트 3개를 `fox_morse.lua`, `fox_clover_catch.lua`, `fox_breaker.lua`, `fox_snake.lua`, `fox_weather_dx.lua`(`mr.get_location()` 사용, 미설정 시 중립 서울 기본값), `fox_spectrum.lua`(아날로그 바늘 `METER` 페이지 포함)로 교체했습니다. 플래시에 상수로 들어 있어 내부 RAM 추가 0 B이고, 첫 부팅 때 `/flash/addons/` 에 설치되어 `.trust` 에 CRC 가 등록됩니다. 기존 사용자 `.lua` 파일은 그대로 둡니다.
- **Get Add-ons (Settings ▸ Add-ons ▸ Get Add-ons)** — 공식 애드온 카탈로그(`example-addons/index.json`)를 목록으로 보여 주고, 항목을 누르면 설치합니다. 다운로드는 네이티브 C 만 수행하고(Lua 는 `/flash` 읽기 전용 유지), 허용 주소는 `raw.githubusercontent.com/GNBD/FoxClover/...` 한 곳뿐입니다. ESP-IDF 인증서 번들 TLS, 카탈로그 32 KiB / 스크립트 128 KiB 상한, 파일 크기·SHA-256 검증, 임시 파일 + rename 원자적 설치, `.trust` CRC 등록을 거치며 **받은 스크립트를 자동 실행하지 않습니다**. `Installed` 상태 표시, Wi-Fi 가 꺼져 있으면 저장된 AP 로 잠시 연결했다가 끝나면 되돌립니다.
- **애드온 안정성 점검** — 애드온 엔진·Lua `mr` API·새 다운로더의 모든 PSRAM 버퍼를 성공·HTTP 오류·크기/SHA 불일치·메모리 부족·취소 경로에서 해제합니다. 최상위 `mr.exit()` 가 뒤이어 `main()` 을 부르던 문제를 고쳤고, 오류 화면은 버튼을 눌러야 닫힙니다. 새 화면 문구는 KO / RU / DE / PT 로 번역했습니다.
- **문서·테스트** — `v2/docs/lua-api.md` 에 내장 6종·Get Add-ons 를 반영하고, 새 호스트 테스트 `test_v223.py`(주소·파일명 허용 목록, SHA-256 일치 및 1비트 변조 거부, 실제 `index.json` 10개 항목 해시 대조, 내장 애드온 동일성·Lua 문법·모의 QoS, 언어 표 위생)를 추가했습니다.

## 화면 갤러리

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/main.png" alt="FoxClover 메인 라디오 화면 — 99.80 MHz FM 스테레오, NHK World Radio Japan 1/3, AFC 알약, RSSI / SNR 막대와 주파수 눈금" width="100%">
      <br>
      <b>메인 라디오</b><br>
      <sub>큼직한 주파수 · AFC 알약 · RDS / EiBi 방송국 줄 · RSSI, SNR, 눈금</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/menu.png" alt="FoxClover 3×2 설정 메뉴 — Radio, Tune, Audio, Display, Pro/RF, System 큰 타일 6개, 타일마다 24×24 아이콘" width="100%">
      <br>
      <b>3×2 메뉴</b><br>
      <sub>Radio · Tune · Audio · Display · Pro/RF · System — 큼직하고 친근한 타일 6개</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/settings.png" alt="FoxClover 설정 하위 화면(Display) — Back, Brightness 80%, Auto brightness, Theme Clover 행과 실제 값" width="100%">
      <br>
      <b>하위 메뉴 — Display</b><br>
      <sub>Back · Brightness · Auto brightness · Theme — 한 줄에 설정 하나씩</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/themes.png" alt="FoxClover 테마 선택기 — Clover, Lavender, Blue, Amber 2×2 카드, 각 카드가 자기 팔레트로 그려짐" width="100%">
      <br>
      <b>테마 선택기</b><br>
      <sub>2×2 시각 카드, 각 카드가 자기 색으로 미리보기</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/weather.png" alt="FoxClover 날씨 화면 — 23 °C 구름 조금, 습도, 풍속, PM10 17, PM2.5 12, 3일 예보" width="100%">
      <br>
      <b>날씨 · 대기질</b><br>
      <sub>현재, 시간별, 3일 예보 · PM10 / PM2.5</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/about.png" alt="FoxClover About 화면 — 둥근 배지, 웨이브 호, 여우귀, 네잎클로버 엠블럼과 FoxClover 워드마크, VERSION 2.1.1, BUILD 261229155625" width="100%">
      <br>
      <b>About</b><br>
      <sub>FoxClover 엠블럼 · VERSION 2.1.1 · BUILD 261229155625</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/where.png" alt="FoxClover Where? DX 지도 — 세계 지도 윤곽, 회색선, EiBi 송신소까지의 대권 호와 방위, SFI 105 Kp 2.3" width="100%">
      <br>
      <b>Where? — DX 지도</b><br>
      <sub>방송국이 어디서 나오는지 세계 지도에 — 거리(km)와 방위</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/bands-bc.png" alt="FoxClover Extras 밴드 — 방송(BC) 화면: B26 WINTER, SFI 105, Kp 2, R0, DAY, GOOD, 9개 BC 미터 밴드 BEST~BAD" width="100%">
      <br>
      <b>Bands — 방송 (BEST / BAD)</b><br>
      <sub>오늘의 단파 방송 밴드를 한눈에 — BEST부터 BAD까지</sub>
    </td>
  </tr>
</table>

<details>
  <summary><b>더 보기 · 추가/고급 화면</b> (4)</summary>
  <br>
  <table>
    <tr>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/bands-ham.png" alt="FoxClover Extras 밴드 — 아마추어(HAM) 화면: 80m부터 10m까지 9개 HAM 밴드, 17m GOOD 선택" width="100%">
        <br>
        <b>Bands — 아마추어 (HAM)</b><br>
        <sub>HAM 9개 밴드, 80 m → 10 m · 밴드를 누르면 기본 NO인 안전한 Jump 확인 시트</sub>
      </td>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/quick.png" alt="FoxClover 퀵 항목 편집기 — Volume, Brightness, Band, Mode, Bandwidth, Step의 스위치만 있는 목록" width="100%">
        <br>
        <b>퀵 항목</b><br>
        <sub>길게 눌러 여는 퀵 리스트를 스위치만으로 편집</sub>
      </td>
    </tr>
    <tr>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/i18n.png" alt="FoxClover 언어 샘플 — 같은 단어를 영어, 한국어, 러시아어, 독일어, 포르투갈어로 안티앨리어싱 4bpp 글꼴로 표시" width="100%">
        <br>
        <b>언어 — EN / KO / RU / DE / PT</b><br>
        <sub>English, 한국어, Русский, Deutsch, Português 내장, 안티앨리어싱 와이드 글리프</sub>
      </td>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/splash-wipe.png" alt="FoxClover 스플래시 — FoxClover 워드마크의 왼쪽에서 오른쪽 색 채우기, 로딩 바 없음" width="100%">
        <br>
        <b>스플래시 — 색 채우기</b><br>
        <sub>왼쪽에서 오른쪽으로 FoxClover 워드마크 색 채우기, 로딩 바 없음 (진행 60 % 시점)</sub>
      </td>
    </tr>
  </table>
</details>

<p align="center">
  <sub>위 UI 미리보기는 모두 펌웨어의 실제 320×170 레이아웃, 글꼴, 팔레트로 호스트에서 그린 미리보기입니다 (카메라 촬영 아님).</sub>
</p>

## 주요 기능

### 순수한 수신과 기억

- **AM / FM / LW / SW** 수신에 SSB + BFO, RDS까지 SI4732로 처리합니다. 이미지에 디코더 코드가 없어 RAM, 플래시, CPU, RF 노이즈 예산을 모두 청취 품질과 안정성에 씁니다.
- **밴드별 기억** — 밴드마다 마지막 주파수, 모드, 스텝을 기억합니다.
- **모드별 기억** — FM / AM / LSB / USB마다 대역폭, AGC, RF gain, SoftMute, AVC, Squelch, BFO, Hi-Cut을 기억합니다.
- **Pro / RF 화면**에 전문 수신 설정을 한 곳에 모았습니다.
- **ATS** 최대 99국, 즐겨찾기, `/flash` 파일 관리자.

### DX와 전파 상황

- **Extras › Bands** — 전파 · 밴드 상태판: 18개 미터 밴드(BC 9 + HAM 9)를 태양 고도, 계절, 우주 날씨로 평가해 `BEST / GOOD / FAIR / POOR / BAD` 배지로 보여 주고, 종합 `GREAT / GOOD / FAIR / POOR / STORM`, `DAY / TWILIGHT / NIGHT`, `R2! / G1! / S1!` 경고 알약까지 한 화면에 스크롤 없이 담습니다.
- **ITU 방송 시즌 자동 판정** — 10월 마지막 일요일부터 `Bxx WINTER`, 3월 마지막 일요일부터 `Axx SUMMER` (예: 2026-12-29 → `B26 WINTER`).
- **NOAA SWPC** — `SFI`, `Kp`와 NOAA `R / S / G` 척도(`noaa-scales.json`)를 백그라운드에서 45분 캐시로 갱신합니다. 오프라인이면 중립 기본값으로 계산하고 값을 지어내지 않고 `--`로 표시합니다.
- **안전한 Jump** — 밴드 행을 눌러도 바로 튜닝하지 않습니다. 확인 시트(`Jump to 31m?` / `9580 kHz  AM`)를 열고 기본 선택은 **NO**이며, YES를 눌러야만 주파수를 맞춥니다.
- **EiBi v3** — ITU 국가 코드와 송신소 코드를 저장하는 단파 방송 시간표. 같은 채널의 다른 방송을 5초마다 `1/N`으로 회전 표시하고, 구버전 DB는 `OLD DB - DOWNLOAD AGAIN`으로 안내하며, 다운로드 실패는 `NO NET`, `LOW MEM`, `HTTP xxx`, `TIMEOUT`, `PARSE 0` 등 사유 코드로 알려 줍니다.
- **Where?** — 오프라인 세계 지도 윤곽, 주야 회색선, 맞춰진 EiBi 송신소까지의 대권 호 · 거리 · 방위, NOAA SFI / Kp 줄.
- **날씨 · 대기질** — Open-Meteo 현재 · 시간별 · 3일 예보와 `PM10` / `PM2.5`, 마지막 응답 캐시.

### 차분한 UI와 테마

- **320×170 화면** — 고정 슬롯 상단바와 알림 큐(`SAVE` 등), 3×2 설정 그리드, 4bpp 안티앨리어싱 글꼴, 24×24 아이콘.
- **다크 테마 4종** — `Clover`, `Lavender`, `Blue`, `Amber`. 2×2 시각 카드 선택기에서 각 카드가 자기 팔레트로 그려집니다.
- **테마를 따라가는 스플래시** — 테마 색 워드마크를 왼쪽에서 오른쪽으로 채우는 색 채우기(로딩 바 없음), 이어서 120 ms / 240 ms 부팅 페이드.
- **PSRAM 스냅샷 전환** — 메뉴 ↔ 라디오, 앞으로/뒤로 전환은 시작할 때 원본과 대상 화면을 PSRAM 스냅샷 두 장으로 한 번만 찍고 프레임마다 가로 조각만 `memcpy`해 보냅니다: 프레임당 1회 전송, 11프레임 유지.
- **퀵 리스트**는 길게 눌러 열고, 스위치만 있는 퀵 항목 편집기로 정리합니다.
- 6단계 첫 부팅 마법사, 대기 화면 끄기, 자동 밝기, 배터리 표시, CPU 80 / 160 / 240 MHz(기본 160).

### 확장성과 언어

- **Lua 5.4.7 애드온** — `-- @name`(선택 `-- @wifi`)으로 선언하는 실행형 앱. 힙은 PSRAM 전용(상한 1 MiB, 스크립트 128 KiB, 화면 명령 큐 512개), 8M 명령 예산, `pcall` 격리로 실패한 애드온은 재부팅 없이 사유를 보여 주고 라디오로 돌아옵니다. 애드온이 화면을 쓰는 동안 BLE · Wi-Fi를 잠시 내렸다가 끝나면 되돌립니다. 내장 Fox 애드온 6종이 들어 있고(첫 부팅 때 `/flash/addons/` 에 복원), **Settings ▸ Add-ons ▸ Get Add-ons** 로 검증된 카탈로그에서 더 받을 수 있습니다. 예제 애드온과 설치 방법: [`example-addons/`](example-addons/README.ko.md).
- **`.layout` 런타임 레이아웃**과 `/flash` 파일 관리자.
- **다국어 지원** — **English / 한국어 / Русский / Deutsch / Português** 내장, `/flash/lang`의 `.lua` 언어팩 추가 로드(5×2 국기 선택, PT/BR 국기, Latin-1·키릴·한글 글리프)와 빠진 키의 English 폴백. 언어팩 가이드: [`example-lang-packs/GUIDE.ko.md`](example-lang-packs/GUIDE.ko.md).

### 군더더기 없는 성능

- 디지털 텍스트 디코더와 내장 OTA가 없어 빌드가 작고 조용합니다.
- 바뀐 영역만 다시 그리며, 대기 화면은 아무것도 다시 그리지 않습니다.
- 라디오·프리셋·애드온·파일·시스템을 하나로 묶은 내장 Web UI(SPA).

## 조작

| 화면 | 돌리기 (Turn) | 누르기 (Press) | 길게 누르기 (Hold) |
|---|---|---|---|
| **메인 라디오** | 튜닝 (축을 누른 채 돌리면 자릿수 이동) | 설정 (3×2 메뉴) | 퀵 리스트 |
| **설정** | 타일 이동 | 항목 열기 | 라디오로 복귀 |
| **퀵 리스트** | 행 이동 | 값 조절 / 옵션 열기 / 켬·끔 | 메인으로 복귀 |
| **테마 선택기** | 커서 이동 | 바로 적용 | Display로 복귀 |
| **퀵 항목** | 행 이동 | 켬 / 끔 | 뒤로 |
| **Extras › Bands** | `BC \| HAM` 토글 ↔ 밴드 행 | 토글 전환 · Jump 확인 열기 (기본 **NO**) | Extras로 복귀 |
| **Where?** | 방송국 | 새로고침 | 뒤로 |
| **날씨** | 현재 / 3일 | 위치 | 뒤로 |

## 테마

| 테마 | 강조색 | 스플래시 워드마크 | 느낌 |
|---|---|---|---|
| **Clover** (기본) | `#66C973` + `#BAACF0` | 초록 `Clover` | `#0C141F` 바탕 · `#152130` 카드 · `#E4ECF5` 글자 |
| **Lavender** | `#BAACF0` | 라벤더 `Fox` | 깊은 자줏빛 슬레이트 |
| **Blue** | `#5FA8E8` | 두 가지 색 `FoxClover` | Clover 배치에 눈이 편한 파랑 |
| **Amber** | `#E8B04C` | 두 가지 색 `FoxClover` | 따뜻한 호박색 DX 테마 |

네 테마 모두 눈이 편하고 디스플레이 RF 노이즈가 낮은 다크 테마입니다.

## 사전 빌드 펌웨어 굽기

> **가장 쉬운 방법 (브라우저 + DBFM v4.3.8):** Chrome 또는 Edge에서 **[gnbdatsmini.netlify.app](https://gnbdatsmini.netlify.app/)**에 접속하면 Web Serial로 **DBFM v4.3.8** 듀얼부트 리커버리와 함께 원클릭으로 설치할 수 있습니다.

사전 빌드 이미지는 [`v2/prebuilt/`](https://github.com/GNBD/FoxClover/tree/main/v2/prebuilt)에 있으며, `v2/`를 ESP-IDF v5.5.2(`esp32s3`)로 빌드한 것입니다. **eFuse, Secure Boot, Flash Encryption은 사용하지 않습니다.**

| 파일 | 플래시 주소 | 크기 | SHA-256 |
|---|---|---|---|
| [`foxclover-merged.bin`](https://raw.githubusercontent.com/GNBD/FoxClover/main/v2/prebuilt/foxclover-merged.bin) | `0x0` — 원클릭: 부트로더 + 파티션 테이블 + OTA 데이터 + 앱 | 2,626,192 B | `2712a2b983217d51452c99a66817e185f3231bc2a751e68408ddeb752a476990` |
| [`foxclover.bin`](https://raw.githubusercontent.com/GNBD/FoxClover/main/v2/prebuilt/foxclover.bin) | `0x10000` — app0 / ota_0 | 2,560,656 B | `7a4d6870f5158b9d21f994218049d5198e4ac826dbefe22148b20463fec8ab7c` |

> **`0x0`에 쓰기 전에는 16 MB 전체 플래시를 꼭 백업하세요.**

```sh
# 1. 먼저 16 MB 전체 백업 (0x0에 쓰면 부트로더 영역이 바뀝니다)
esptool.py --chip esp32s3 -p <port> -b 460800 read_flash 0x0 0x1000000 flash-backup.bin
```

원클릭 이미지 (부트로더 + 파티션 테이블 + OTA 데이터 + 앱):

```sh
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x0 foxclover-merged.bin
```

앱 영역만 (App0 `0x10000`):

```sh
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x10000 foxclover.bin
```

- 플래시: 16 MB, QIO, 80 MHz. 파티션 테이블: `nvs 0x9000 20K | otadata 0xE000 8K | app0 0x10000 3.5M | app1 0x390000 3.5M | ffat 0x710000 1.3M | recovery 0x860000 1.6M | littlefs 0xA00000 5.6M | …`
- `PROJECT_NAME`은 2.1.1부터 `foxclover`라서 이미지 파일명도 `foxclover.bin` / `foxclover-merged.bin`입니다. 예전 `miniradio-v2*.bin` 이름은 2.1.0까지 사용했습니다. BLE 광고 이름과 Wi-Fi AP SSID는 둘 다 `FoxClover`입니다.
- 자세한 내용: [`v2/prebuilt/README.md`](https://github.com/GNBD/FoxClover/blob/main/v2/prebuilt/README.md).

## 소스에서 빌드

ESP-IDF v5.5.2, 타깃 `esp32s3` 기준입니다.

```sh
cd v2
idf.py build
idf.py merge-bin
```

- 빌드 번호는 앱 디스크립터의 시각(`YYMMDDHHMMSS`)에서 나오며 증분 빌드에서는 캐시됩니다. 새로 찍으려면 빌드 전에 `build/esp-idf/esp_app_format/CMakeFiles/__idf_esp_app_format.dir/esp_app_desc.c.obj`를 지우세요.
- `idf.py merge-bin`은 `build/merged-binary.bin`을 만들고, 배포 이미지는 `v2/prebuilt/`에 복사해 둡니다.

## 호스트 테스트

순수 로직과 생성기 검사는 [`v2/test/host/`](https://github.com/GNBD/FoxClover/tree/main/v2/test/host)에 있고 보통의 Python 3에서 실행됩니다.

```sh
python3 v2/test/host/test_swap565.py
python3 v2/test/host/test_hero_size.py
python3 v2/test/host/test_phase3_pure.py
python3 v2/test/host/test_splash_brand.py
python3 v2/test/host/test_v201_fixes.py
python3 v2/test/host/test_v210_bands.py
python3 v2/test/host/test_v225.py
python3 v2/test/host/test_v226.py
python3 v2/test/host/test_v227.py
python3 v2/test/host/test_v228.py
python3 v2/test/host/test_v229.py
```

## 저장소 구성

| 경로 / 브랜치 | 내용 |
|---|---|
| `main` | FoxClover 2.2.9 |
| [`v2-renewal`](https://github.com/GNBD/FoxClover/tree/v2-renewal) | 개발 브랜치 |
| [`miniradio-last`](https://github.com/GNBD/FoxClover/tree/miniradio-last) | 이전 `main` — miniradio 1.2.33, 디코더 라인 보존 |
| [`v2/`](https://github.com/GNBD/FoxClover/tree/main/v2) | FoxClover ESP-IDF 프로젝트 (빌드 대상) |
| `main/`, `components/`, `docs/`, `nuttx/` | 예전 miniradio 1.x 소스 라인 |
| [`v2/docs/ui.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/ui.md) | 화면별 UI 명세 |
| [`v2/docs/lua-api.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/lua-api.md) | Lua 애드온 API |

## 라이선스 및 크레딧

FoxClover는 **MIT 라이선스**입니다 — [`LICENSE`](https://github.com/GNBD/FoxClover/blob/main/LICENSE)를 보세요. 서드파티 고지는 [`licenses/`](https://github.com/GNBD/FoxClover/tree/main/licenses)에 있습니다.

**MIT License · Copyright (c) miniradio Contributors & FoxClover**

감사합니다: `miniradio` 기여자들, **EiBi**(단파 방송 시간표), **NOAA SWPC**(우주 날씨), **Open-Meteo**(날씨 · 대기질), **LovyanGFX**, **Lua**.
