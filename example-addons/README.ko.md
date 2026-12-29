# FoxClover 예제 애드온

FoxClover에서 바로 실행하는 작은 Lua 애드온 모음입니다.

> **베타.** 애드온은 FoxClover 샌드박스에서 실행되는 실행형 Lua 앱입니다. 애드온이 화면을 쓰는 동안 라디오는 백그라운드에서 계속 재생되고, 스크립트 상한은 64 KiB이며, 실패한 애드온은 재부팅 없이 사유를 보여 주고 라디오로 돌아옵니다. 전체 실시간 API(`mr.read_rsq()`, `mr.get_eibi()`, `mr.get_time()`)를 쓰려면 **FoxClover v2.2.1 이상**을 권장합니다. API 문서: [`v2/docs/lua-api.md`](../v2/docs/lua-api.md)

## 애드온 목록

| 파일 | 분류 | `-- @wifi` | 조작 (다이얼) | 설명 | 내려받기 |
|---|---|---|---|---|---|
| [`fox_weather_dx.lua`](fox_weather_dx.lua) | 날씨 · 스페이스 DX | 예 | 돌리기: 페이지 · 누르기: 새로고침 · 길게: 종료 | 애니메이션 3페이지 화면: **NOW**(실시간 시계, 하늘 장면, 기온·체감·습도·풍속·기압, PM2.5/PM10), **7-DAY** 예보(미니 아이콘, 강수 확률, 전체 최저→최고 범위 막대), **SPACE DX**(SFI, Kp, 태양풍, NOAA R/S/G 등급, Kp 기록 막대). 자료: Open-Meteo + NOAA SWPC. 파일 위쪽의 `LAT` / `LON`을 사는 도시로 고치세요(기본값: 서울). | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_weather_dx.lua) |
| [`fox_band_scan.lua`](fox_band_scan.lua) | DX 도구 | 아니오 | 돌리기: 커서 이동·청취 · 누르기: 다시 스캔 · 길게: 종료 | 실시간 밴드 스캐너. 현재 밴드의 정확한 범위를 자동으로 잡아 음소거 상태로 훑고, 실시간 RSSI/SNR 막대 그래프와 TOP 3 방송국(AM/SW는 EiBi 이름)을 그립니다. 2.2.1+ 필요. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_band_scan.lua) |
| [`fox_clover_catch.lua`](fox_clover_catch.lua) | 미니게임 | 아니오 | 돌리기: 이동 · 누르기: 시작/재시작 · 길게: 종료 | 네잎클로버 잡기 — 작은 여우를 몰아 클로버(+10)와 DX 별(+30)을 잡고 정적 스파크(-하트 1)를 피합니다. 라디오는 계속 재생됩니다. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_clover_catch.lua) |
| [`fox_breaker.lua`](fox_breaker.lua) | 미니게임 | 아니오 | 돌리기: 패들 이동 · 누르기: 발사/재시작 · 길게: 종료 | Fox Breaker — FoxClover 네온 다크 테마와 클로버 벽돌 무늬의 클래식 벽돌깨기. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_breaker.lua) |
| [`fox_snake.lua`](fox_snake.lua) | 미니게임 | 아니오 | 돌리기: 90° 조종 · 누르기: 시작/재시작 · 길게: 종료 | 클로버 스네이크 — 회전 다이얼 하나에 맞춘 클래식 뱀 게임(왼쪽 = 반시계, 오른쪽 = 시계 방향). | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_snake.lua) |
| [`fox_api_test.lua`](fox_api_test.lua) | 개발자 도구 | 예 | 돌리기: 페이지 넘김 · 누르기: 네트워크 + 탐색 테스트 · 길게: 종료 | Lua API 자체 점검: 약 72개의 실제 `mr.*` 호출(게터, 복원 포함 세터, 권한 확인, 그리기, 파일시스템)을 실행하고 라디오 상태를 되돌립니다. 파괴적·차단성 API는 `SKIP`으로 남깁니다. 누르면 라이브 `http_get`과 `seek` + 복원 테스트도 실행합니다. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_api_test.lua) |

최소 펌웨어: 날씨와 밴드 스캐너는 2.2.1+가 필요하고(라이브 `mr.get_time()`, `mr.read_rsq()`, `mr.get_eibi()`), 미니게임과 API 테스트는 2.2.0+에서 동작합니다.

## 설치 방법

1. **내려받기** — 이 폴더에서 원하는 `.lua` 파일을 내려받습니다(표의 `raw` 링크도 같은 파일입니다).
2. **라디오에 올리기** — 라디오의 웹 UI → **Files** 탭 → `/flash/addons/` 폴더 → **Upload**로 `.lua` 파일을 올립니다. (웹 UI의 **Add-ons** 탭에서도 `/flash/addons`로 바로 올릴 수 있습니다.)
3. **라디오에서 실행** — 메인 라디오 화면에서 다이얼을 눌러 메뉴를 열고 → **애드온**으로 들어갑니다. `/flash/addons/`의 `.lua` 파일이 **애드온 설정** 아래에 알파벳순으로 자동 표시됩니다.
   - 처음에는 **출처 불명 허용**을 켜야 합니다: **애드온 → 애드온 설정 → 출처 불명 허용**. 꺼져 있으면 서드파티 `.lua`는 `출처 불명 허용이 꺼져 있음` 안내와 함께 실행되지 않습니다. (`Root`는 이 예제들에 필요 없습니다.)
4. **Wi-Fi 애드온** — `-- @wifi` 애드온(`fox_weather_dx.lua`, `fox_api_test.lua`)은 먼저 라디오를 Wi-Fi(STA)에 연결해 두세요 — **메뉴 → 네트워크 → Wi-Fi** 또는 웹 UI → **System → Wi-Fi**. 실행 중에는 애드온이 Wi-Fi를 직접 올립니다. `fox_weather_dx.lua`는 파일 위쪽의 `LAT` / `LON`을 사는 도시로 고치세요(기본값: 서울).
5. **종료** — 언제든 다이얼을 길게 누르면 애드온을 끝내고 라디오로 돌아갑니다.

## index.json

[`index.json`](index.json)은 애드온 6개의 기계 판독용 목록입니다(id, 파일, 제목, 분류, `@wifi`, 최소 펌웨어, 바이트 크기, SHA-256, raw URL). 도구나 웹 브라우저에서 활용할 수 있습니다.
