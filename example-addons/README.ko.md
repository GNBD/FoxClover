# FoxClover 예제 애드온

FoxClover에서 바로 실행하는 작은 Lua 애드온 모음입니다.

> **베타.** 애드온은 FoxClover 샌드박스에서 실행되는 실행형 Lua 앱입니다. 애드온이 화면을 쓰는 동안 라디오는 백그라운드에서 계속 재생되고, 스크립트 상한은 2.2.10부터 512 KiB(2.2.2~2.2.9는 128 KiB, 2.2.1은 64 KiB)이며, 실패한 애드온은 재부팅 없이 사유를 보여 주고 라디오로 돌아옵니다. 전체 실시간 API(`mr.read_rsq()`, `mr.get_eibi()`, `mr.get_time()`)를 쓰려면 **FoxClover v2.2.2 이상**을 권장합니다. API 문서: [`v2/docs/lua-api.md`](../v2/docs/lua-api.md) ([English](../v2/docs/lua-api.en.md))
>
> **직접 애드온을 만드나요?** [애드온 개발 가이드 — 규칙과 실제 함정](GUIDE.ko.md) ([English](GUIDE.md))을 먼저 읽어 보세요: 화면 명령 큐 512개 제한(2.2.1은 192개), 글꼴 3종류와 `mr.text(..., bg)`, `mr.http_get()` 상한, `mr.set_band()`/`mr.set_mode()` 오류, RSQ 타이밍과 음소거 복원, 메모리 한계, 하드웨어 경계를 다룹니다.

## 애드온 목록 (10)

### 유틸리티 · 도구

| 파일 | 최소 FW | `-- @wifi` | 조작 (다이얼) | 설명 | 내려받기 |
|---|---|---|---|---|---|
| [`fox_weather_dx.lua`](fox_weather_dx.lua) | 2.2.1 | 예 | 돌리기: 페이지 · 누르기: 새로고침 · 길게: 종료 | 애니메이션 3페이지 화면: **NOW**(실시간 시계, 하늘 장면, 기온·체감·습도·풍속·기압, PM2.5/PM10), **7-DAY** 예보(미니 아이콘, 강수 확률, 전체 최저→최고 범위 막대), **SPACE DX**(SFI, Kp, 태양풍, NOAA R/S/G 등급, Kp 기록 막대). 자료: Open-Meteo + NOAA SWPC. 파일 위쪽의 `LAT` / `LON`을 사는 도시로 고치세요(기본값: 서울). | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_weather_dx.lua) |
| [`fox_console.lua`](fox_console.lua) | 2.2.1 | 아니오 | 돌리기: 이동 / 조정 · 누르기: 열기 / 편집 / 확인 · 길게: 종료 | Fox Console — 6화면 라디오 대시보드: **TUNER**(주파수, 밴드, 모드, 위/아래 탐색), **AUDIO**(볼륨, 음소거, 스테레오, AGC), **SIGNAL**(라이브 RSSI/SNR 막대와 피크 표시), **PRESETS**(불러오기·저장), **SYSTEM**(배터리, 밴드, 모드, 볼륨, 밝기, 테마), **ABOUT**. `pcall` 밴드 순환, 문자열 모드 이름, 라이브 `mr.read_rsq()`와 `mr.get_time()` 시계. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_console.lua) |
| [`fox_morse.lua`](fox_morse.lua) | 2.2.0 | 아니오 | 왼쪽: 닷(`·`) · 오른쪽: 대시(`–`) · 누르기: 확정 / 공백 · 길게: 종료 | 모스(CW) 패들 변환기 — 다이얼로 닷(`.`)과 대시(`-`)를 넣고, 누르면 글자를 확정하거나(버퍼가 비면 공백) 1.25초 멈추면 진행 막대와 함께 자동 확정합니다. 입력한 부호, 복호된 글자, 이진 트리 다음 글자 힌트, 복호문을 보여주며 ITU A–Z, 0–9, 주요 문장부호와 SOS를 다룹니다. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_morse.lua) |
| [`fox_spectrum.lua`](fox_spectrum.lua) | 2.2.1 | 아니오 | 돌리기: 페이지(LIVE ↔ RF ↔ METER) · 누르기: 피크 초기화 / 스팬 변경 · 길게: 종료 | 스펙트럼 · VU 스위트 — 3페이지: **LIVE**(RSSI/SNR 16칸 LED VU 막대, 흐르는 궤적, 열 띠; 소리 켜짐), **RF**(± 스팬 RF 스펙트럼 훑기와 피크 홀드 막대, SDR 스캔 바 워터폴; 훑는 동안 음소거), **METER**(아날로그 바늘 2개). 오디오 FFT가 아니라 RF RSSI/SNR 값으로 그립니다. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_spectrum.lua) |
| [`fox_loop_scan.lua`](fox_loop_scan.lua) | 2.2.1 | 아니오 | 돌리기: 커서(순환 중) / ± 간격(고정 시) · 누르기: 멈춰서 청취 / 순환 재개 · 길게: 종료 | 무한 순환 밴드 스캐너 v2 — FM 전 채널을 정확히 0.1 MHz 간격(87.5 → 108.0 MHz, 206채널)으로 계속 훑고, 41개의 막대로 묶으면서 막대마다 가장 센 정확한 0.1 MHz 주파수를 기억합니다. 큰 주파수 표시, AM/SW는 EiBi 방송 이름. 누르면 고른 채널에 정확히 멈춰 소리를 내고, 멈춘 상태에서 돌리면 ±0.1 MHz(AM/SW 5/9 kHz)로 미세 조정합니다. 종료 시 주파수·음소거 복원. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_loop_scan.lua) |
| [`fox_band_scan.lua`](fox_band_scan.lua) | 2.2.1 | 아니오 | 돌리기: 커서 이동·청취 · 누르기: 다시 스캔 · 길게: 종료 | 실시간 밴드 스캐너 — 현재 밴드의 정확한 범위를 자동으로 잡아 음소거 상태로 훑고, 실시간 RSSI/SNR 막대 그래프와 TOP 3 방송국(AM/SW는 EiBi 이름)을 그립니다. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_band_scan.lua) |

### 게임

| 파일 | 최소 FW | `-- @wifi` | 조작 (다이얼) | 설명 | 내려받기 |
|---|---|---|---|---|---|
| [`fox_clover_catch.lua`](fox_clover_catch.lua) | 2.2.0 | 아니오 | 돌리기: 이동 · 누르기: 시작/재시작 · 길게: 종료 | 네잎클로버 잡기 — 작은 여우를 몰아 클로버(+10)와 DX 별(+30)을 잡고 정적 스파크(-하트 1)를 피합니다. 라디오는 계속 재생됩니다. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_clover_catch.lua) |
| [`fox_breaker.lua`](fox_breaker.lua) | 2.2.0 | 아니오 | 돌리기: 패들 이동 · 누르기: 발사/재시작 · 길게: 종료 | Fox Breaker — FoxClover 네온 다크 테마와 클로버 벽돌 무늬의 클래식 벽돌깨기. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_breaker.lua) |
| [`fox_snake.lua`](fox_snake.lua) | 2.2.0 | 아니오 | 돌리기: 90° 조종 · 누르기: 시작/재시작 · 길게: 종료 | 클로버 스네이크 — 회전 다이얼 하나에 맞춘 클래식 뱀 게임(왼쪽 = 반시계, 오른쪽 = 시계 방향). | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_snake.lua) |

### 진단 · 개발자 도구

| 파일 | 최소 FW | `-- @wifi` | 조작 (다이얼) | 설명 | 내려받기 |
|---|---|---|---|---|---|
| [`fox_api_test.lua`](fox_api_test.lua) | 2.2.0 | 예 | 돌리기: 페이지 넘김 · 누르기: 네트워크 + 탐색 테스트 · 길게: 종료 | 전체 API 테스트 — 약 72개의 실제 `mr.*` 호출(게터, 복원 포함 세터, 권한 확인, 그리기, 파일시스템)을 실행하고 라디오 상태를 되돌립니다. 파괴적·차단성 API는 `SKIP`으로 남깁니다. 누르면 라이브 `http_get`과 `seek` + 복원 테스트도 실행합니다. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_api_test.lua) |

최소 펌웨어: 날씨·콘솔·스펙트럼·순환 스캐너·밴드 스캐너는 2.2.1+가 필요하고(라이브 `mr.get_time()`, `mr.read_rsq()`, `mr.get_eibi()`), 모스·미니게임·API 테스트는 2.2.0+에서 동작합니다.

## 설치 방법

1. **내려받기** — 이 폴더에서 원하는 `.lua` 파일을 내려받습니다(표의 `raw` 링크도 같은 파일입니다).
2. **라디오에 올리기** — 라디오의 웹 UI → **Files** 탭 → `/flash/addons/` 폴더 → **Upload**로 `.lua` 파일을 올립니다. (웹 UI의 **Add-ons** 탭에서도 `/flash/addons`로 바로 올릴 수 있습니다.)
3. **라디오에서 실행** — 메인 라디오 화면에서 다이얼을 눌러 메뉴를 열고 → **애드온**으로 들어갑니다. `/flash/addons/`의 `.lua` 파일이 **애드온 설정** 아래에 알파벳순으로 자동 표시됩니다.
   - 처음에는 **출처 불명 허용**을 켜야 합니다: **애드온 → 애드온 설정 → 출처 불명 허용**. 꺼져 있으면 서드파티 `.lua`는 `출처 불명 허용이 꺼져 있음` 안내와 함께 실행되지 않습니다. (`Root`는 이 예제들에 필요 없습니다.)
4. **Wi-Fi 애드온** — `-- @wifi` 애드온(`fox_weather_dx.lua`, `fox_api_test.lua`)은 먼저 라디오를 Wi-Fi(STA)에 연결해 두세요 — **메뉴 → 네트워크 → Wi-Fi** 또는 웹 UI → **System → Wi-Fi**. 실행 중에는 애드온이 Wi-Fi를 직접 올립니다. `fox_weather_dx.lua`는 파일 위쪽의 `LAT` / `LON`을 사는 도시로 고치세요(기본값: 서울).
5. **종료** — 언제든 다이얼을 길게 누르면 애드온을 끝내고 라디오로 돌아갑니다.

## index.json

[`index.json`](index.json)은 애드온 10개의 기계 판독용 목록입니다(id, 파일, 제목, 분류, `@wifi`, 최소 펌웨어, 바이트 크기, SHA-256, raw URL). 도구나 웹 브라우저에서 활용할 수 있습니다.
