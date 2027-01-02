<p align="center">
  <img src="docs/images/banner.png" alt="FoxClover — 순수한 청취와 DX를 위한 차분한 미니멀 포켓 라디오 OS" width="100%">
</p>

<p align="center">
  <a href="README.md">English</a> · <b>한국어</b>
</p>

<p align="center">
  <a href="https://github.com/GNBD/FoxClover/blob/main/v2/prebuilt/README.md"><img src="https://img.shields.io/badge/Version-2.2.13-BAACF0?style=flat-square&amp;labelColor=152130" alt="Version 2.2.13"></a>
  <img src="https://img.shields.io/badge/ESP32--S3-N16R8-66C973?style=flat-square&amp;labelColor=152130" alt="ESP32-S3 N16R8">
  <img src="https://img.shields.io/badge/SI4732-receiver-66C973?style=flat-square&amp;labelColor=152130" alt="SI4732 receiver">
  <img src="https://img.shields.io/badge/ESP--IDF-v5.5.2-BAACF0?style=flat-square&amp;labelColor=152130" alt="ESP-IDF v5.5.2">
  <a href="https://github.com/GNBD/FoxClover/blob/main/LICENSE"><img src="https://img.shields.io/badge/License-MIT-66C973?style=flat-square&amp;labelColor=152130" alt="License MIT"></a>
  <img src="https://img.shields.io/badge/Build-270102120525-BAACF0?style=flat-square&amp;labelColor=152130" alt="Build 270102120525">
</p>

<p align="center">
  <sub>ATS-Mini 포켓 라디오 펌웨어 · ESP32-S3 N16R8 + SI4732 · 320×170 · AM / FM / LW / SW · SSB · RDS</sub>
</p>

## FoxClover 소개

FoxClover는 펌웨어 재설치 없이 확장하는 **Lua 애드온**을 중심으로 한 ATS-Mini 포켓 라디오 펌웨어입니다. 라디오를 들 때 실제로 중요한 것, 즉 **순수한 청취, 깔끔한 수신, 눈이 편한 다크 테마, 빠르고 부드러운 전환, 작은 화면에 맞는 실용적인 DX 도구**에 집중했습니다. 코어는 가볍고 단단하게 유지하고, 필요한 기능은 Lua 애드온으로 자유롭게 확장합니다.

아무것도 버리지 않았습니다. 예전 `miniradio` 라인(v1.2.33)은 [`miniradio-last`](https://github.com/GNBD/FoxClover/tree/miniradio-last) 브랜치에 그대로 보존되어 있고, v1.2.33 릴리스도 손대지 않았습니다. FoxClover는 `main`의 [`v2/`](https://github.com/GNBD/FoxClover/tree/main/v2)에 있습니다.

> **아직 초반이에요:** FoxClover는 아직 초기 단계라 방향이 완전히 잡히지 않았어요. 포켓 라디오에 진짜 필요한 기능들을 하나씩 모색하면서 꾸준히 추가해 나가려 합니다. 아이디어나 피드백은 언제든 Issues로 편하게 남겨 주세요.

이름이 왜 **FoxClover**냐고요? 그냥 여우랑 네잎클로버를 좋아해서예요.

> **버전 기록:** 모든 릴리스의 전체 노트는 [`CHANGELOG.md`](CHANGELOG.md), 다운로드는 [GitHub Releases](https://github.com/GNBD/FoxClover/releases)에 있습니다.

## Lua 애드온 쇼케이스

아래 4개 화면은 전부 **Lua 5.4.7 스크립트 애드온**입니다. 펌웨어를 다시 올리지 않고 바로 실행되며, 직접 만들어 올릴 수도 있습니다. 기본 Fox 애드온은 펌웨어에 들어 있고, 더 많은 애드온은 **Settings ▸ Add-ons ▸ Get Add-ons**에서 설치하며, 직접 만든 `.lua`는 `/flash/addons/`에 넣으면 됩니다 ([Lua API](v2/docs/lua-api.md) · [English](v2/docs/lua-api.en.md) · [애드온 가이드](example-addons/GUIDE.ko.md) · [예제 애드온](example-addons/README.ko.md)).

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/addon-3d-demo.png" alt="Lua 3D 데모 애드온 화면 — ICOSAHEDRON speed 3, 초록·연보라·하늘색 와이어프레임 정이십면체, 아래에 FOX + CLOVER 문구" width="100%">
      <br>
      <b>3D Demoscene — ICOSAHEDRON</b><br>
      <sub>Lua만으로 그리는 와이어프레임 3D — 큐브 · 정이십면체 · 토러스 · 워프 · MODE7 · 돌리기: 속도 · 누르기: 다음 장면 · 길게: 종료</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/addon-meteor.png" alt="Lua 유성우 애드온 화면 — 남보라 밤하늘 그라데이션, 반달과 별, 꼬리를 그리는 유성들, 언덕 위 여우 실루엣" width="100%">
      <br>
      <b>Meteor Shower — 밤하늘</b><br>
      <sub>별이 흐르는 밤하늘과 여우 실루엣 · 돌리기: 유성 빈도 10단계 · 누르기: 조용한 소원 한 줄 · 길게: 종료</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/addon-spectrum.png" alt="FoxClover FOX SPEC 애드온 RF 페이지 — 9580k, LIVE/RF/METER 탭 중 RF 선택, 초록·노랑 스펙트럼 막대와 워터폴, 하단 +/-150k PK 9585k 56dB, MUTE 배지" width="100%">
      <br>
      <b>FOX SPEC — RF 스펙트럼</b><br>
      <sub>±150 kHz 스팬을 훑어 피크 홀드 막대와 워터폴로 그리는 RF 페이지 (LIVE · RF · METER 3페이지) · 호스트 렌더, RF 세기 값은 시뮬레이션</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/addon-band-scan.png" alt="FoxClover Band Scanner 애드온 화면 — SCAN SW AM 15164k 54dB/29, 2300k~26100k 밴드 막대 그래프, TOP 3 피크 #1 15164k CRI, #2 21597k NHK World, #3 17737k FEBC" width="100%">
      <br>
      <b>Band Scanner — SW 스윕</b><br>
      <sub>밴드 전체를 음소거 상태로 훑어 RSSI 막대와 TOP 3 피크를 EiBi 방송국 이름과 함께 표시 · 호스트 렌더, RF 세기 값은 시뮬레이션</sub>
    </td>
  </tr>
</table>

<p align="center">
  <sub>실제 Lua 애드온 스크립트를 펌웨어와 같은 4bpp 폰트 · 팔레트 · 그리기 규칙으로 호스트에서 렌더한 미리보기입니다 (카메라 촬영 아님). FOX SPEC과 Band Scanner의 RF 세기 값은 호스트 시뮬레이션입니다.</sub>
</p>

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
      <img src="docs/images/weather.png" alt="FoxClover v2.2.11 Weather NOW 화면 — Korea, Seoul, CLEAR, -10°, 시간별 8칸, FINE DUST FAIR AQI 58, WIND 14 km/h NW, HUMIDITY 25%" width="100%">
      <br>
      <b>날씨 · 대기질 (v2.2.11)</b><br>
      <sub>NOW 하늘 띠 · 시간별 8칸 · 미세먼지 AQI · 바람 · 습도 (총 6페이지)</sub>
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
  <tr>
    <td colspan="2" align="center" valign="top">
      <img src="docs/images/weather-pages.png" alt="FoxClover v2.2.11 Weather 6페이지 — NOW, 7-DAY, DETAILS, SUN & SPACE, HF BANDS NOW, LOCATIONS" width="100%">
      <br>
      <b>Weather 6페이지 (v2.2.11)</b><br>
      <sub>NOW · 7-DAY · DETAILS · SUN &amp; SPACE · HF BANDS NOW · LOCATIONS</sub>
    </td>
  </tr>
</table>

<details>
  <summary><b>더 보기 · 추가/고급 화면</b> (6)</summary>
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
    <tr>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/splash.gif" alt="FoxClover 부팅 스플래시 애니메이션 — 네잎클로버와 여우 귀가 피어나고 FoxClover 워드마크가 나타남" width="100%">
        <br>
        <b>스플래시 — 60 fps</b><br>
        <sub>클로버-여우 부팅 스플래시 1.62초 (v2.2.9 최적화, GIF)</sub>
      </td>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/layout-editor.png" alt="FoxClover v2.2.11 레이아웃 에디터 실제 화면 — 320×170 캔버스, 레이어 목록, 속성 패널, 템플릿과 팔레트 버튼" width="100%">
        <br>
        <b>레이아웃 에디터 (v2.2.11)</b><br>
        <sub>로컬 <code>/ui</code> · 웹 <code>/editor/</code> — 실제 브라우저 UI 캡처</sub>
      </td>
    </tr>
  </table>
</details>

<p align="center">
  <sub>위 화면 미리보기는 펌웨어의 실제 320×170 레이아웃, 글꼴, 팔레트로 호스트에서 그린 미리보기입니다 (카메라 촬영 아님). 레이아웃 에디터 화면은 실제 브라우저 UI를 캡처한 것입니다.</sub>
</p>

## 주요 기능

### 순수한 수신과 기억

- **AM / FM / LW / SW** 수신에 SSB + BFO, RDS까지 SI4732로 처리합니다. 가벼운 코어가 RAM, 플래시, CPU, RF 노이즈 예산을 모두 청취 품질과 안정성에 쓰고, 더 필요한 기능은 Lua 애드온으로 확장합니다.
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
- **날씨 · 대기질 (6페이지)** — Open-Meteo 기반 `NOW`(움직이는 하늘 띠, 시간별 8칸, 미세먼지 / US AQI, 바람, 습도), `7-DAY`, `DETAILS`, `SUN & SPACE`, `HF BANDS NOW`, `LOCATIONS`(IP 자동 + 저장 위치 최대 10곳). 마지막 응답은 캐시합니다.

### 차분한 UI와 테마

- **320×170 화면** — 고정 슬롯 상단바와 알림 큐(`SAVE` 등), 3×2 설정 그리드, 4bpp 안티앨리어싱 글꼴, 24×24 아이콘.
- **다크 테마 4종** — `Clover`, `Lavender`, `Blue`, `Amber`. 2×2 시각 카드 선택기에서 각 카드가 자기 팔레트로 그려집니다.
- **테마를 따라가는 스플래시** — 테마 색 워드마크를 왼쪽에서 오른쪽으로 채우는 색 채우기(로딩 바 없음), 이어서 120 ms / 240 ms 부팅 페이드.
- **PSRAM 스냅샷 전환** — 메뉴 ↔ 라디오, 앞으로/뒤로 전환은 시작할 때 원본과 대상 화면을 PSRAM 스냅샷 두 장으로 한 번만 찍고 프레임마다 가로 조각만 `memcpy`해 보냅니다: 프레임당 1회 전송, 11프레임 유지.
- **퀵 리스트**는 길게 눌러 열고, 스위치만 있는 퀵 항목 편집기로 정리합니다.
- 6단계 첫 부팅 마법사, 대기 화면 끄기, 자동 밝기, 배터리 표시, CPU 80 / 160 / 240 MHz(기본 160).

### 확장성과 언어

- **Lua 5.4.7 애드온** — `-- @name`(선택 `-- @wifi`)으로 선언하는 실행형 앱. 힙은 PSRAM 전용(상한 2 MiB, 스크립트 512 KiB, 화면 명령 큐 512개), 8M 명령 예산, `pcall` 격리로 실패한 애드온은 재부팅 없이 사유를 보여 주고 라디오로 돌아옵니다. 애드온이 화면을 쓰는 동안 BLE · Wi-Fi를 잠시 내렸다가 끝나면 되돌립니다. 내장 Fox 애드온 6종이 들어 있고(첫 부팅 때 `/flash/addons/` 에 복원), **Settings ▸ Add-ons ▸ Get Add-ons** 로 검증된 카탈로그에서 더 받을 수 있습니다. 예제 애드온과 설치 방법: [`example-addons/`](example-addons/README.ko.md).
- **내장 레이아웃 에디터(`/ui`)** — 라디오가 띄우는 웹 페이지에서 320×170 화면을 직접 디자인합니다: 실시간 캔버스, 끌어서 이동 / 크기 조절, 레이어, 쉬운 속성 패널, 템플릿 3종, 팔레트 프리셋 4종 + 색 선택기, 원클릭 저장 / 적용 / 초기화, JSON `/api/ui/*` API까지. 저장한 `.layout` 파일은 `/flash` 파일 관리자와 Theme ▸ Custom Layout에서도 쓸 수 있습니다.
- **다국어 지원** — **English / 한국어 / Русский / Deutsch / Português** 내장, `/flash/lang`의 `.lua` 언어팩 추가 로드(5×2 국기 선택, PT/BR 국기, Latin-1·키릴·한글 글리프)와 빠진 키의 English 폴백. 언어팩 가이드: [`example-lang-packs/GUIDE.ko.md`](example-lang-packs/GUIDE.ko.md).

### 군더더기 없는 성능

- 디지털 텍스트 디코더와 내장 OTA가 없어 빌드가 작고 조용합니다.
- 바뀐 영역만 다시 그리며, 대기 화면은 아무것도 다시 그리지 않습니다.
- 라디오·프리셋·애드온·파일·시스템을 하나로 묶은 내장 Web UI(SPA)와 `/ui` 내장 레이아웃 에디터.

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
| **날씨** | 6페이지: Now / 7-Day / Details / Sun & Space / HF Bands / Locations | 위치 (Sun & Space는 새로고침) | 뒤로 |

## 테마

| 테마 | 강조색 | 스플래시 워드마크 | 느낌 |
|---|---|---|---|
| **Clover** (기본) | `#66C973` + `#BAACF0` | 초록 `Clover` | `#0C141F` 바탕 · `#152130` 카드 · `#E4ECF5` 글자 |
| **Lavender** | `#BAACF0` | 라벤더 `Fox` | 깊은 자줏빛 슬레이트 |
| **Blue** | `#5FA8E8` | 두 가지 색 `FoxClover` | Clover 배치에 눈이 편한 파랑 |
| **Amber** | `#E8B04C` | 두 가지 색 `FoxClover` | 따뜻한 호박색 DX 테마 |

네 테마 모두 눈이 편하고 디스플레이 RF 노이즈가 낮은 다크 테마입니다.

## v2.2.13 새 소식

- **`/addon` 양방향 통신** — `POST /addon/cmd`(기존 웹 로그인 상속, 메시지 최대 2048 B)가 브라우저 명령을 8칸 PSRAM 대기줄에 넣고, 애드온이 새 `mr.web_poll()`로 가장 오래된 메시지부터 꺼냅니다(비면 `nil`). 애드온 종료 시 대기줄도 함께 비웁니다.
- **내장 Web UI 링크** — `Add-ons` 탭과 `System → Links`에 `Open /addon page` 버튼을 추가하고, 안내 링크를 `gnbd.github.io/FoxClover/`로 바꿨습니다.
- **애드온 목록 32 → 64개** — `ADDONS_MENU_MAX`를 64로 올렸습니다.
- **`Files` 인코더 렉 수정** — 용량과 파일 목록을 `reload()` 때 한 번만 읽어 캐시하고, 인코더를 돌릴 때는 커서·스크롤 창만 옮깁니다.
- **부팅 `Auto-run` + 애드온 액션 시트 + `Pin`** — 부팅 때 최초 1번만 실행할 애드온 하나를 지정할 수 있고(`Add-ons → Settings → Auto-run`, `RECOVERY → CONTINUE BOOT`/비정상 리셋·coredump 직후에는 이번 부팅만 건너뜀), 항목을 누르면 `Run` · `Auto-run ON/OFF` · `Pin/Unpin` · `Rename` · `Delete` · `Back` 6줄 액션 시트가 열립니다. 고정(`Pin`)한 애드온은 목록 맨 위에 `*` 표시와 함께 정렬됩니다.
- **실험 — 내부 RF/EMI 멜로디 (`mr.rf_tone` / `mr.rf_play` / `mr.rf_stop`)** — **실험 · 잘 작동 안 함**: 실기에서는 LW에서만 단일 하이톤 노이즈로 들리고 음정 구분이 되지 않습니다. RF 반송파를 백라이트 PWM(`LEDC 타이머 0/채널 0`)과 분리한 `LEDC 타이머 1/채널 1`로 옮긴 뒤 백라이트가 정상 유지되는 것은 실기에서 확인했습니다.
- **실험 — 외부 I²S 마이크 RX (`mr.mic_setup` / `mr.mic_level` / `mr.mic_stop`)** — **실험 · 실기기 미검증**(단독 RX, GPIO 11~14만, Root 전용, 기본 OFF). 내부 플래시 핀 GPIO 26~32도 I²S·RF 핀 예약에 추가했습니다.
- **빌드** — `270102120525` · `foxclover.bin` 2,797,888 B · `foxclover-merged.bin` 2,863,424 B · app0 여유 872,128 B (`0xD4EC0`).

## 사전 빌드 펌웨어 굽기

> **가장 쉬운 방법 (브라우저 + DBFM v4.3.8):** Chrome 또는 Edge에서 **[gnbd.github.io/FoxClover/install.html](https://gnbd.github.io/FoxClover/install.html)**을 열면 Web Serial로 **DBFM v4.3.8** 듀얼부트 리커버리와 함께 원클릭으로 설치할 수 있습니다. 설치 전에 페이지의 **16 MB 백업하기** 버튼으로 전체 플래시를 먼저 백업하세요.

사전 빌드 이미지는 [`v2/prebuilt/`](https://github.com/GNBD/FoxClover/tree/main/v2/prebuilt)에 있으며, `v2/`를 ESP-IDF v5.5.2(`esp32s3`)로 빌드한 것입니다. **eFuse, Secure Boot, Flash Encryption은 사용하지 않습니다.**

| 파일 | 플래시 주소 | 크기 | SHA-256 |
|---|---|---|---|
| [`foxclover-merged.bin`](https://raw.githubusercontent.com/GNBD/FoxClover/main/v2/prebuilt/foxclover-merged.bin) | `0x0` — 원클릭: 부트로더 + 파티션 테이블 + OTA 데이터 + 앱 | 2,863,424 B | `bdcd906aa42225a692f4c4f59597f8db25db3246c5b7dd73982dcc1f0e7e1e35` |
| [`foxclover.bin`](https://raw.githubusercontent.com/GNBD/FoxClover/main/v2/prebuilt/foxclover.bin) | `0x10000` — app0 / ota_0 | 2,797,888 B | `4522dbadca0adda78f648bcfd74eaebe3468e6f2bb9afc61cd1c531f6dbb42f7` |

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
python3 v2/test/host/test_v2210.py
python3 v2/test/host/test_v2211.py
python3 v2/test/host/test_v2212.py
python3 v2/test/host/test_v2213.py
```

## 저장소 구성

| 경로 / 브랜치 | 내용 |
|---|---|
| `main` | FoxClover 2.2.13 |
| [`v2-renewal`](https://github.com/GNBD/FoxClover/tree/v2-renewal) | 개발 브랜치 |
| [`miniradio-last`](https://github.com/GNBD/FoxClover/tree/miniradio-last) | 이전 `main` — miniradio 1.2.33, 디코더 라인 보존 |
| [`v2/`](https://github.com/GNBD/FoxClover/tree/main/v2) | FoxClover ESP-IDF 프로젝트 (빌드 대상) |
| `main/`, `components/`, `docs/`, `nuttx/` | 예전 miniradio 1.x 소스 라인 |
| [`v2/docs/ui.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/ui.md) | 화면별 UI 명세 |
| [`v2/docs/lua-api.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/lua-api.md) · [`lua-api.en.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/lua-api.en.md) | Lua 애드온 API (한국어 · EN) |

## 라이선스 및 크레딧

FoxClover는 **MIT 라이선스**입니다 — [`LICENSE`](https://github.com/GNBD/FoxClover/blob/main/LICENSE)를 보세요. 서드파티 고지와 라이선스 전문, 데이터 출처는 [`licenses/THIRD_PARTY_NOTICES.md`](https://github.com/GNBD/FoxClover/blob/main/licenses/THIRD_PARTY_NOTICES.md)에 정리했습니다.

FoxClover는 독립적인 비영리 오픈소스 라디오 펌웨어 프로젝트이며, 비슷한 이름을 사용하는 무관한 아티스트·상점·웹사이트와 아무런 관련이 없습니다.

**MIT License · Copyright (c) miniradio Contributors & FoxClover**

감사합니다: `miniradio` 기여자들, **Galmuri**(Lee Minseo, SIL OFL 1.1), **Noto Sans CJK**(SIL OFL 1.1), **Liberation Sans**(SIL OFL 1.1), **NanumGothic**(SIL OFL 1.1), **Open-Meteo**(날씨 · 대기질, CC BY 4.0), **NOAA SWPC**(우주 날씨, 퍼블릭 도메인), **EiBi**(단파 방송 시간표), **ESP Web Tools**(Apache-2.0), **LovyanGFX**, **Lua**.
