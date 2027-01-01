# FoxClover 애드온 개발 가이드 — 규칙과 실제 함정 (v2.2.12)

**FoxClover v2.2.12**에서 안정적으로 동작하는 Lua 애드온을 위한 실전 규칙입니다. 아래 수치는 모두 현재 펌웨어 소스(`v2/components/display/display.cpp`, `v2/main/lua_mr.c`, `v2/main/addons.c`, `v2/main/addon_web.c`, `v2/main/main.c`, `v2/main/adc_theory.h`)와 [`v2/docs/lua-api.md`](../v2/docs/lua-api.md)에서 확인했습니다. (English: [`v2/docs/lua-api.en.md`](../v2/docs/lua-api.en.md))

## 1. 화면 명령 큐: 2.2.5~2.2.12는 2048개 / 16,384자 (2.2.2는 512개 / 8,192자, 2.2.1은 192개) — 한 번에 모아 그리고 전체 재그리기는 피하세요

애드온 태스크는 화면을 직접 소유하지 않습니다. `mr.clear`, `mr.rect`, `mr.text`, `mr.line`, `mr.circle`, `mr.fill_circle`, `mr.pixel`, `mr.scroll_rect`, `mr.flush` 같은 모든 그리기 호출은 화면 명령 큐(`v2/components/display/display.cpp`)에 쌓이고, UI 태스크가 따로 꺼내 그립니다.

- **FoxClover 2.2.12 (2.2.5와 동일):** `DISPLAY_CMD_MAX = 2048` 명령, `DISPLAY_TEXT_MAX = 16,384` 글자 바이트 — 둘 다 PSRAM (내부 RAM 0 B).
- **FoxClover 2.2.2:** `DISPLAY_CMD_MAX = 512` 명령, `DISPLAY_TEXT_MAX = 8,192` 글자 바이트.
- **FoxClover 2.2.1:** `DISPLAY_CMD_MAX = 192` 명령, `DISPLAY_TEXT_MAX = 3072` 글자 바이트.

한 번에 큐 크기를 넘게 쌓이면 초과분은 **아무 안내 없이 버려집니다**(`s_cmd_dropped++`). 화면에는 점선처럼 끊긴 선, 사라진 글자, 덜 그려진 프레임, 느려짐으로 나타납니다.

**2.2.5 진단 도구:** `mr.disp_dropped()` 가 지금까지 버려진 그리기 요청 수를 돌려줍니다. 워터폴·스펙트럼처럼 자주 그리는 애드온은 이 값이 늘면 프레임 간격을 늘리거나 다시 그리는 칸을 줄이세요. 그리고 `mr.flush(true)`(동기 flush)는 이 호출 전에 쌓인 명령이 실제로 패널까지 나갈 때까지 최대 **150 ms** 기다린 뒤 `true`(끝까지 전송) / `false`(시간 초과 또는 종료 요청)를 돌려줍니다 — 화면을 바꾼 직후 바로 다음 화면을 그리기 전에 유용합니다. 인자 없는 `mr.flush()` 는 지금까지처럼 즉시 반환하는 비동기입니다.

**2.2.10 애드온 페이싱 — 30 fps 상한:** 애드온이 화면을 소유한 동안 라디오 메인 루프는 짧은 슬롯(4 ms 이하)으로 깨어나되 반복 주기를 **30 fps(33 ms)** 로 일정하게 묶습니다. 그래서 33 ms보다 빠르게 그려도 화면에 더 빨리 나오지 않고 배터리·발열·명령 큐만 소모합니다. 그리기 루프는 `mr.sleep(33)` 안팎으로 맞추세요.

**서드파티 애드온 실기 테스트에서 나온 세 가지 규칙:**

1. **매 프레임 전체 화면을 다시 그리지 마세요** — 특히 몇백 ms마다 도는 폴링 루프에서요. 고정 틀(헤더·카드·라벨·하단 안내)은 처음 한 번만 그리고, 매 틱에는 바뀐 사각형과 글자만 다시 그리세요. 매 프레임 전체를 다시 그리면 눈에 띄게 느려지고 큐가 넘칩니다.
2. **첫 화면을 그리는 루프 안에서 타일·카드마다 `mr.flush()`를 부르지 마세요.** 한 장씩 그릴 때마다 flush하면 타일이 하나씩 순서대로 툭툭 튀어나와 보입니다. 고정 화면을 먼저 한 번에 다 그린 뒤 `mr.flush()`를 한 번만 부르세요. 고정 화면이 정말 크면 **약 140~150개 명령 이하 2덩어리**로 나눠 그 사이에만 flush하세요(2.2.1의 192개 큐에서 안전한 상한). 2.2.2는 큐가 512개 명령 / 8,192글자 바이트라 여유가 크지만, 모아서 그리는 편이 여전히 매끄럽습니다.
3. **스크롤 영역에는 `mr.scroll_rect(x, y, w, h, dx, dy[, fill_col])`를 쓰세요.** 사각형 안의 픽셀을 **지연 명령 1개**로 밀어 줍니다(양수 dx/dy는 오른쪽/아래로 이동, 빈 곳은 `fill_col`, 기본 `COLOR_BG`). 워터폴에 딱 맞으며, 줄마다 다시 그리지 않아도 됩니다.

```lua
-- 나쁜 예: 한 프레임에 250개 넘게 쌓여 2.2.1에서는 뒷부분이 버려지고
-- 2.2.2에서도 프레임이 무거워짐
for i = 1, 60 do
  mr.rect(8 + i * 5, 40, 4, 90, CARD2, 0)
  mr.rect(8 + i * 5, 40, 4, rssi * 2, col, 0)
  mr.text(8 + i * 5, 132, "12", MUTED, 8, CARD2)
end
mr.flush()
```

```lua
-- 나쁜 예: 타일 루프 안에서 flush -> 타일이 하나씩 튀어나옴
for i = 1, 20 do
  draw_tile(i)
  mr.flush()          -- 순차 팝인
end
```

```lua
-- 좋은 예: 고정 화면을 먼저 다 그리고 flush 한 번
for i = 1, 20 do draw_tile(i) end   -- 140~150개 명령을 넘으면
mr.flush()                          -- 2덩어리로 나눠 그 사이에만 flush

-- 좋은 예: 매 틱에는 바뀐 막대 2개만 다시 그림
if need_bg then
  for i = 1, 60 do mr.rect(8 + i * 5, 40, 4, 90, CARD2, 0) end
  mr.flush()          -- 약 60개, UI 태스크가 꺼낼 시간을 줌
  need_bg = false
end
draw_bar(prev_i)      -- 약 3개
draw_bar(cur_i)       -- 약 3개
mr.flush()
```

```lua
-- 좋은 예: 워터폴은 줄마다 다시 그리지 않고 명령 1개로 민다
mr.scroll_rect(VIEW_X, TOP, VIEW_W, VIEW_H, 0, 1, BG)  -- 아래로 1 px 이동
mr.rect(NEW_X, TOP, 1, VIEW_H, signal_col, 0)          -- 새 줄/열만 그림
mr.flush()
```

## 2. `mr.text(x, y, s, col, sz, bg)`: `bg`를 넘기고, 글꼴은 3종류뿐입니다

`v2/main/lua_mr.c`의 `l_text()` 기준:

- 6번째 인자 `bg`는 선택입니다. 생략하면 글자 뒤에 `UI_BG`(화면 배경색) 사각형이 그려집니다. 카드·칩·배지처럼 다른 색 면 위에서는 글자마다 배경색 상자가 생겨 보기 나빠집니다. 화면 배경이 아닌 면 위에 쓸 때는 **그 면의 색을 `bg`로 넘기세요**.
- `sz`는 정확히 세 글꼴로만 갈립니다:

| `sz` | 글꼴 | 줄 높이 | 주로 쓰는 곳 |
|---|---|---|---|
| `<= 8` | TINY | 10 px | 상단 바, 라벨, 힌트, 값 |
| `9..25` | SMALL | 16 px | 제목, 목록 행 (`sz` 생략 시 기본값 15) |
| `>= 26` | LARGE | 32 px | 큰 주파수·값 표시 |

중간 크기는 없습니다. `sz = 10`, `11`, `12`, `13`은 모두 같은 16 px SMALL로 그려지므로 좁은 배치를 줄여 주지 않습니다 — 작게 쓰려면 `8` 이하, 크게 쓰려면 `26` 이상으로 지정하세요.

정렬할 때는 `#s * 6`으로 어림하지 말고 2.2.2의 `mr.text_w(s, sz)`로 실제 픽셀 폭을 재세요 — 같은 글꼴 단계와 한글·키릴 넓은 글자 폭이 그대로 반영됩니다(오른쪽 정렬은 `x - mr.text_w(s, sz)`).

```lua
-- 나쁜 예: bg 생략 -> 카드 위에 화면색 상자가 생김
mr.rect(6, 24, 308, 42, CARD, 5)
mr.text(14, 36, "READY", TEXT, 15)

-- 좋은 예: 뒤에 깐 카드와 같은 색을 bg로 지정
mr.rect(6, 24, 308, 42, CARD, 5)
mr.text(14, 36, "READY", TEXT, 15, CARD)
```

## 3. `mr.http_get()` 크기·시간 제한, 그리고 `/flash`는 읽기 전용

- `mr.http_get(url[, max])`는 `본문, 상태, 사유`를 돌려줍니다.
- `max`는 본문 상한으로 **기본 4,096바이트**, 64~**65,536바이트(64 KiB)**로 잘립니다 — **2.2.2** 기준이며 2.2.1에서는 16,384바이트였습니다. 응답 버퍼는 호출할 때만 PSRAM에 잡았다가 돌려줍니다. 64 KB가 넘는 응답은 잘리므로 큰 JSON은 한 덩어리로 파싱되지 않습니다. 필요한 만큼만 요청하거나(`mr.http_get(url, 512)`) 본문이 작은 API를 고르세요.
- HTTP 클라이언트의 `timeout_ms`는 **10,000 ms(10초)**로 — **2.2.2** 기준이며 2.2.1에서는 8,000 ms였습니다. 전체 전송 시간이 아니라 데이터가 끊긴 뒤 기다리는 시간(비활동 타임아웃)입니다. 10초 동안 응답이 없으면 짧은 사유와 함께 실패합니다. 리다이렉트(301/302/303/307/308)는 최대 3회 따라갑니다.
- **2.2.10 `mr.http_post(url, body[, content_type])`:** POST 요청으로 `본문, 상태, 사유`를 돌려줍니다(성공이면 사유 `nil`). 응답 본문은 최대 4 KiB, `content_type` 기본 `"application/json"`, `body` 상한 **8 KiB**(넘으면 `nil, 0, "body too large (max 8192)"`), 타임아웃 10초, 리다이렉트 최대 3회(307/308은 POST 유지, 301/302/303은 GET 전환), 종료 요청 시 즉시 중단(`E_EXIT`)입니다.
- 네트워크를 쓰려면 Wi-Fi가 필요합니다. 파일 맨 위에 `-- @wifi`를 두거나 `mr.wifi_on()`을 부르세요. 애드온 모드에서는 Wi-Fi가 기본으로 꺼져 있고, 꺼져 있으면 `http_get`은 `nil, "Wi-Fi is off"`를 돌려줍니다.
- `/flash`는 Lua에서 **읽기 전용**입니다. `mr.fs_write`, `mr.fs_append`, `mr.fs_remove`, `mr.fs_mkdir`은 항상 `nil, "read-only add-on"`을 돌려줍니다. 애드온은 CSV나 설정 파일을 저장할 수 없으니 실행 중 상태는 RAM에만 두세요. 파일은 웹 UI **Files** 탭이나 `/api/files`로 올립니다. `mr.fs_read()`는 2.2.10부터 최대 **512 KiB**(2.2.2~2.2.9는 128 KiB, 2.2.1은 64 KiB)를 돌려줍니다.
- **2.2.5 애드온별 저장소:** `/flash` 읽기 전용은 그대로지만, Root 없이도 자기만의 작은 키/값 저장소를 쓸 수 있습니다 — `mr.store_get(key[, default])` / `mr.store_set(key, val)`(값이 `nil` 이면 키 삭제). 파일은 `/flash/addons/.data/<파일명>.kv` 하나이고 다른 애드온·다른 경로에는 닿지 않습니다. 한도는 애드온당 **4096 B**, 키 32 B(`[A-Za-z0-9_.-]`), 값 256 B. 문자열·숫자·불리언을 지원하고, 실행 중에는 PSRAM 에만 들고 있다가 **애드온이 끝날 때 바뀐 경우에만 한 번** 플래시에 씁니다.

## 4. `mr.set_band(i)`는 오류를 내고, 모드는 문자열 이름을 쓰세요

- `mr.set_band(idx)`는 `idx < 0` 또는 `idx >= band_count`일 때 `false`를 돌려주지 않고 Lua 오류(`E_ARG: band index`)를 냅니다. 밴드를 돌리거나 훑어볼 때는 `pcall`로 감싸세요:

```lua
if not pcall(mr.set_band, idx) then
  -- 범위 밖: 처음으로 돌리거나 원래대로 되돌리기
end
```

- `mr.set_mode(v)`는 숫자 `0..3` 또는 문자열 `"FM"`, `"AM"`, `"LSB"`, `"USB"`(대소문자 무시)를 받습니다. 밴드·모드 표의 순서가 바뀌었을 때 다른 모드가 조용히 잡히지 않도록 **문자열 이름**을 쓰는 편이 안전합니다. 모르는 이름이나 0..3 밖의 숫자는 `E_ARG: mode name` / `E_ARG: mode index` 오류를 냅니다. 기본 모드가 FM인 밴드에서는 `set_mode`가 FM으로 유지됩니다.
- `mr.get_mode()`는 `인덱스, 배지 문자열`(예: `0, "FM"`)을 돌려줍니다. 표시와 비교에는 두 번째 값을 쓰세요.

## 5. 라이브 RSQ, 튜닝 안정화 시간, 음소거 관리

- `mr.read_rsq()`는 `{ rssi =, snr =, valid =, freq_hz = }`를 돌려줍니다(FoxClover **2.2.1 이상**; 2.2.0에서는 `mr.get_rssi()` / `mr.get_snr()`). SI4732에서 RSQ_STATUS 명령 한 번으로 RSSI와 SNR을 함께 읽습니다. 결과는 20 ms 동안 캐시되고, `mr.set_freq`, `mr.set_band`, `mr.set_mode`로 튜닝이 바뀌면 캐시가 즉시 버려집니다.
- **RSSI/SNR 미터나 워터폴 표시를 `r.valid`로 막지 마세요.** 약한 방송에서는 `r.valid`가 `false`여도 `rssi`/`snr`은 충분히 쓸 만한 실시간 값입니다. 숫자와 막대는 그대로 보여 주고, `r.valid`는 "튜닝된 방송" 배지를 덧붙일 때만 쓰세요.

```lua
-- 좋은 예: 약한 신호도 숫자/막대를 그대로 표시, valid는 배지 힌트로만
local r = mr.read_rsq()
local rssi, snr = r.rssi or 0, r.snr or 0
draw_bar(rssi, snr)                    -- 약한 신호도 보이게
if r.valid then draw_badge("TUNED") end

-- 나쁜 예: valid 뒤에 숨겨 약한 신호를 전부 놓침
if r.valid then draw_bar(r.rssi, r.snr) end
```

- `mr.set_freq(hz)` 뒤에는 **약 22~30 ms** 쉬었다가(`mr.sleep(22)` ~ `mr.sleep(30)`) RSQ를 읽으세요. 예제 스캐너들은 한 단계마다 22~28 ms를 씁니다. 너무 빨리 읽으면 이전 채널의 값이 돌아올 수 있습니다.
- 훑는 동안은 음소거하세요: 스캔 전에 `mr.set_mute(true)`, 훑기 화면을 나가거나 종료할 때 `mr.set_mute(orig_mute)`와 `mr.set_freq(orig_freq)`로 되돌립니다.
- FoxClover 2.2.1 이상은 애드온이 끝날 때 애드온 실행 전의 **음소거** 상태를 자동으로 되돌리지만, 주파수와 볼륨 변경은 애드온이 남긴 값 그대로 남습니다. 시작할 때 `orig_freq = mr.get_freq()`, `orig_mute = mr.get_mute()`를 저장해 두고 `"long"`에서 직접 되돌리세요.

## 6. 메모리 단편화: `LOW MEM: task`

- Lua 힙(PSRAM, **2.2.10~2.2.12 상한 2 MiB** — 2.2.5는 1 MiB, 2.2.1은 512 KiB, `LUA_MEM_LIMIT`)과 스크립트 버퍼(PSRAM, **2.2.10~2.2.12 최대 512 KiB**, 실행할 때 실제 파일 크기 + 1 B만 할당 — 2.2.5는 128 KiB, 2.2.1은 64 KiB, `ADDON_SCRIPT_MAX`)는 여유가 있지만, 병목은 애드온 FreeRTOS 태스크 스택입니다. 이 스택은 **내부 RAM**에서 잡아야 합니다. `addons.c`는 **16 KB → 12 KB → 10 KB** 순서로 시도하고, 모두 실패하면 `LOW MEM: task (16K need, free N, blk M)`를 띄우고 실행하지 않습니다.
- 2.2.2의 `addons_run_path()`는 이전 `addon_app` 태스크가 실제로 회수(`vTaskDelete` → idle 태스크)되고 내부 RAM 가장 큰 빈 블록이 **16 KB**에 이를 때까지 최대 **400 ms** 기다린 뒤 다음 태스크를 만듭니다. 그래도 부족하면 스택 사다리를 타고, 실패 안내에 실제 free·가장 큰 블록 바이트를 표시합니다.
- 내부 RAM은 여전히 비동기로 돌아옵니다. 스크립트가 작아도 애드온을 연달아 빠르게 실행하거나 Wi-Fi/BLE를 내린 직후에 바로 실행하면 이 오류가 날 수 있습니다. 실행 사이에 잠깐 쉬세요(펌웨어도 Wi-Fi/BLE를 내린 뒤 50 ms 쉽니다).
- 스크립트는 작게 유지하고(2.2.10부터 상한 512 KiB, 2.2.5는 128 KiB — 상한 근처까지 채우지 말 것), 그리기 루프 안에서는 메모리를 새로 만들지 마세요. 표는 한 번 만들어 재사용하고, 문자열 연결이 많은 반복은 피하세요. 한 번 실행에 **8,000,000 명령** 예산이 있으며, 넘으면 `E_BUDGET`으로 끝납니다.

## 7. 하드웨어 한계와 공개 배포 규칙

- **Lua에서는 오디오를 읽을 수 없습니다.** 기본 보드에서 SI4732의 오디오 출력은 앰프로 바로 가고 ESP32-S3의 ADC 입력에 연결돼 있지 않아, 애드온이 오디오를 샘플링할 수 없습니다. Lua로 오디오 FFT나 디지털 모드 디코더를 만들 수 없으며, 스펙트럼·워터폴·VU 도구는 오디오가 아니라 RF 값(`mr.read_rsq()`의 RSSI/SNR)으로 그립니다. 반대로 외부 I²S DAC(MAX98357A 등)으로의 HTTP MP3 **재생**은 2.2.12부터 실험적으로 열려 있습니다(12.3, 기본 OFF · 하드웨어 미검증).
- **GPIO (Root 전용).** 쓸 수 있는 핀은 11, 12, 13, 14, 22, 23, 24, 25입니다.
- **ADC2 테스트 샘플러 (Root 전용, EXPERIMENTAL / UNVERIFIED — 이론·호스트 테스트만).** 2.2.2의 `mr.adc_sample(pin[, count, rate_hz])`는 GPIO 11~14(`GPIO11 = ADC2_CH0`)에서 12비트 ADC2 원시값을 읽습니다. `count` 16~1024, `rate_hz` 100~20000(자동 클램프, 최대 약 1초). ADC2는 Wi-Fi 무선과 공유하므로 Wi-Fi가 켜져 있으면 `nil, "wifi active (ADC2 conflict)"`로 거부합니다. Wi-Fi를 끄거나 `-- @wifi`를 쓰지 않는 상태에서만 시도하세요. 실기 타이밍·정확도는 아직 검증되지 않았습니다.
- **출처 불명 허용.** 서드파티 `.lua`를 받아 쓰는 사람은 먼저 **애드온 → 애드온 설정 → 출처 불명 허용**을 켜야 합니다. 꺼져 있으면 `Unknown sources is off` 안내와 함께 차단됩니다. 예제들은 Root가 필요 없고, Root 전용 API는 스크립트를 멈추지 않고 `nil, "root required: <api>"`를 돌려줍니다.
- **공유 스크립트에 개인 정보를 넣지 마세요.** 공개하는 애드온에 자신의 GPS 좌표·주소·호출부호를 박아 두지 마세요. `fox_weather_dx.lua`처럼 파일 위쪽에 표시가 분명한 상수(기본 서울 `LAT` / `LON`)로 두어 각 사용자가 자기 위치를 넣게 하세요. 2.2.2에는 라디오에 저장된 날씨/위치 설정을 돌려주는 `mr.get_location()`(`{ lat, lon, name }`)이 있어 하드코딩 기본값 자체를 없앨 수 있습니다.
- **깔끔하게 종료하세요.** 입력 루프에서 `"long"`을 처리하거나 스크립트를 끝까지 실행하고, 위험한 호출은 `pcall`로 감싸세요(`-- @hold`를 선언했다면 `"long"`에서 `mr.exit()` 또는 `return`으로 직접 빠져나와야 합니다 — 12.1). 실패한 애드온은 재부팅 없이 **비치명 전체 화면 오류 화면**을 띄웁니다. **2.2.10**부터 4테마 색을 따르는 차분한 카드 디자인에 원형 `!` 아이콘, 두 줄 안내("애드온 실행 중 문제가 발생하여 / 잠시 중단했습니다."), Lua 오류의 `위치`(파일·줄, 예: `addons/yuri_meteor3.lua (line 97)`)·`코드`(`E_RUNTIME`)·`내용` 세 줄, 하단 10px 안내를 보여 줍니다. 이 화면은 라디오 소리를 그대로 두고, 자동으로 사라지지 않으며 새 버튼 입력으로만 닫힙니다(2.2.5부터). 예전의 0.6초 토스트(39자 잘림)는 더 이상 오류 표시에 쓰지 않습니다. 라디오 상태(주파수·음소거) 복원은 스크립트가 해야 합니다.
- **2.2.2의 설정 저장.** 애드온이 실행 중일 때는 `mr.set_freq`, `mr.set_band`, `mr.set_mode`, `mr.set_vol` 같은 잦은 조작이 자동 NVS 저장을 켜지 않습니다(플래시 수명 보호, 애드온 화면 위에 `SAVE` 칩이 덮이지 않음). 애드온 중 저장되는 것은 명시적 `mr.save_settings()`와 `mr.preset_save()`뿐이고, 자동 저장은 애드온이 끝난 뒤로 미뤄집니다.

## 8. 2.2.2 새로 추가된 API 7종 한눈에 보기

FoxClover **2.2.2**에서 새로 들어온 Lua API 7종입니다. 인자·반환값의 자세한 규격과 예제는 [`v2/docs/lua-api.md`](../v2/docs/lua-api.md)에 있습니다.

| API | 돌려주는 값 | 한 줄 설명 |
|---|---|---|
| `mr.scroll_rect(x, y, w, h, dx, dy[, fill_col])` | — | 사각형 안 픽셀을 **지연 명령 1개**로 민다(양수 dx/dy = 오른쪽/아래, 빈 곳은 `fill_col`, 기본 `COLOR_BG`). 워터폴에 적합 |
| `mr.text_w(s[, sz])` | 픽셀 폭 | `mr.text()`와 같은 글꼴 단계(`sz <= 8` TINY, `9..25` SMALL, `>= 26` LARGE)로 그렸을 때의 폭. 한글·키릴 넓은 글자 포함 — `#s * 6` 어림값 대신 오른쪽/가운데 정렬에 쓴다 |
| `mr.get_lang()` | 문자열 | 현재 언어 코드(`"en"`, `"ko"`, `"ru"`, `"de"`, `"pt"`, 외부 언어팩 코드) |
| `mr.get_band_range()` | `min_hz, max_hz, step_hz` | 현재 밴드의 시작·끝·기본 스텝(Hz). FM `87.5..108 MHz`·`100 kHz` 같은 값을 코드에 박지 않아도 된다 |
| `mr.get_location()` | `{ lat=, lon=, name= }` | 기기에 저장된 날씨/위치 설정. `"lat,lon"`은 그대로, 도시 이름은 마지막으로 찾은 좌표, 비어 있으면 서울 기본값 |
| `mr.get_solar()` | `{ sfi=, kp=, r=, s=, g=, pm10=, pm25=, ok= }` | 캐시된 우주날씨·대기질 값만 읽는다. **Wi-Fi를 켜거나 새로 받지 않는다**. `ok`는 SFI 또는 Kp가 있을 때만 `true`, 없는 항목은 `0` |
| `mr.adc_sample(pin[, count, rate_hz])` | `{ pin=, count=, rate_hz=, samples={ ... } }` 또는 `nil, 사유` | **Root 전용, EXPERIMENTAL / UNVERIFIED(이론·호스트 테스트만)**. GPIO `11..14`(ADC2_CH0..3)의 12비트 원시값을 읽는다. `count` 16..1024, `rate_hz` 100..20000(자동 클램프, 전체 약 1초 이하), 기본은 256개·8000 Hz. Wi-Fi가 켜져 있으면 `nil, "wifi active (ADC2 conflict)"`로 거부 |

## 9. 2.2.5 새로 추가·변경된 API 한눈에 보기

FoxClover **2.2.5**에서 바뀐 Lua API 입니다. 자세한 규격은 [`v2/docs/lua-api.md`](../v2/docs/lua-api.md)에 있습니다.

| API | 돌려주는 값 | 한 줄 설명 |
|---|---|---|
| `mr.store_get(key[, default])` | 값 또는 `default`/`nil` | **Root 불필요.** 애드온 전용 격리 저장소에서 읽기(문자열·숫자·불리언). 키가 없으면 `default`(없으면 `nil`), 잘못된 키면 `nil, "invalid key"` |
| `mr.store_set(key, val)` | `true` 또는 `nil, 사유` | **Root 불필요.** 저장, `val == nil` 이면 키 삭제. 한도: 전체 4096 B / 키 32 B / 값 256 B. 넘으면 `nil, "store full"`·`nil, "value too large"`. 종료할 때 바뀐 게 있을 때만 한 번 플래시에 씀 |
| `mr.disp_dropped()` | 정수 | 화면 명령 큐가 가득 차 버린 그리기 요청 수 |
| `mr.flush([sync])` | 없음 또는 `true`/`false` | 기본은 비동기(이전과 같음). `true` 면 쌓인 명령이 패널까지 나갈 때까지 최대 150 ms 기다리고 결과를 돌려준다 |
| `mr.i2s_setup(bclk, lrck, din[, mclk, rate])` | bool 또는 `nil, 사유` | **2.2.5부터 Root 전용** — Root 가 꺼져 있으면 `nil, "root required: i2s_setup"` |

- **`audio_stream` 메모:** 2.2.5에서 스트림 태스크의 9,216 B 스택 버퍼(`int32 tmp[1152*2]`)를 없애고 `int16 pcm[]` 안에서 제자리로 볼륨을 곱하도록 고쳤습니다(스테레오는 `int32` 단어를 `int16` 처럼 읽어 소리가 깨지던 버그도 함께). 외부 I²S DAC 실기 검증은 아직 안 됐으니 작은 볼륨부터 시험하세요.
- **`Weather` 4페이지 / IP 자동 위치:** 날씨 앱은 `NOW` · `7-DAY` · `SPACE / DX` · `LOCATIONS` 4페이지가 됐습니다. 위치 설정이 비어 있거나 `AUTO` 면 배경 태스크가 키 없는 IP 지오로케일(`ipwho.is`, 실패 시 `get.geojs.io`)로 국가·도시를 찾고(오프라인이면 서울 기본값), 저장된 위치는 최대 10개(`wxlist`, NVS)입니다. `mr.get_location()` 은 `AUTO` 일 때 실제로 해석된 도시 이름(`name`)과 좌표를 돌려주고, `Where?` 화면도 `RX Country, City > TX Country, Place` 를 보여 줍니다.

## 10. 더블 클릭(350 ms)과 Lua 5.4.7 · `LUA_32BITS=1` 주의사항

### 10.1 더블 클릭은 `mr.millis()` 로 직접

인코더 버튼 이벤트는 `left` · `right` · `click` · `long` 4종뿐입니다. **네이티브 `double` 이벤트는 일부러 넣지 않았습니다** — 클릭 응답에 지연이 생기지 않도록 짧게 누르면 즉시 `click` 이 오기 때문입니다. 더블 클릭이 필요하면 시각으로 직접 만드세요:

```lua
-- 같은 주파수에서 350 ms 안에 click 이 두 번 오면 더블 클릭
local last_click = -100000
local last_x = -1

local function poll_double()
  local ev = mr.poll_input()
  if ev == "click" then
    local t = mr.millis()
    local x = mr.get_freq() / 1000
    if last_x == x and (t - last_click) <= 350 then
      last_click = -100000        -- 두 번째 클릭 소비
      return true
    end
    last_click = t                -- 첫 클릭: 보통 클릭 동작은 여기서
    last_x = x
  end
  return false
end
```

`mr.millis()` 는 부팅 후 ms 이고 약 49.7일마다 한 바퀴 도므로 항상 `(t - last) <= 350` 처럼 **차이**로 비교하세요. `mr.sleep(10)`~`mr.sleep(20)` 루프에서 `mr.poll_input()` 을 계속 불러야 입력을 놓치지 않습니다.

### 10.2 Lua 5.4.7 · `LUA_32BITS=1` — 없는 수학 함수

펌웨어 Lua 는 5.4.7, `LUA_32BITS=1` 입니다(정수 32비트, 실수 float). 표준 라이브러리는 `base`, `table`, `string`, `math`, `utf8` 만 열려 있고 `LUA_COMPAT_MATHLIB` 가 꺼져 있어 옛 함수가 빠져 있습니다.

| 있는 것 | 없는 것 | 대신 쓸 것 |
|---|---|---|
| `math.atan(y, x)` | `math.atan2` | `math.atan(y, x)` — 2인자 `atan` 이 `atan2` 와 같습니다 |
| `math.exp`, `math.log`, `math.sqrt`, `math.floor`, `math.fmod`, `math.abs`, `math.sin/cos/tan` | `math.pow`, `math.cosh`, `math.sinh`, `math.tanh`, `math.log10` | `x ^ y`, 지수 함수로 직접 계산 |

```lua
local b = math.atan(dy, dx)   -- 좋은 예 (math.atan2 는 nil)
local r = x ^ 2               -- math.pow 대신
```

## 11. 2.2.10에서 추가된 한도·API 한눈에 보기

FoxClover **2.2.10**에서 바뀐 애드온 한도와 새 Lua API 입니다. 자세한 규격은 [`v2/docs/lua-api.md`](../v2/docs/lua-api.md)에 있습니다.

| 항목 | 돌려주는 값 | 한 줄 설명 |
|---|---|---|
| 스크립트 상한 | **512 KiB** (`ADDON_SCRIPT_MAX`) | 2.2.5의 128 KiB → 512 KiB. 실행할 때 상한만큼 통째로 잡지 않고 **실제 파일 크기 + 1 B**만 PSRAM 에서 할당하며, 부족하면 `E_NOMEM` |
| Lua 힙 상한 | **2 MiB** (`LUA_MEM_LIMIT`) | 2.2.5의 1 MiB → 2 MiB. PSRAM 전용, 내부 RAM 폴백 없음 |
| 화면 페이싱 | 30 fps (33 ms) 상한 | 애드온이 화면을 소유한 동안 라디오 메인 루프가 33 ms 주기로 상한을 걸어 배터리·발열·명령 큐를 차분하게 유지 |
| `mr.bitmap(x, y, w, h, data[, fg[, bg]])` | — | **1비트 스프라이트**를 지연 명령 **1개**로 그린다. `data` 는 행 우선 MSB-first 바이트 문자열, 행마다 `(w+7)/8` 바이트(총 `((w+7)/8)*h` 바이트 이상). 비트 1 = `fg`(기본 `COLOR_TEXT`), 0 = `bg`(기본 `COLOR_BG`). `w<=320, h<=170`, 데이터가 짧으면 `pcall` 가능한 Lua 오류 |
| `mr.get_palette()` | 테이블 | 현재 활성 테마의 RGB565 색 표 `{bg, panel, cell, hl, hsel, line, track, fg, muted, accent, accent_hi, gold, ok, warn, red, blue, alt, on_accent}`. 색을 하드코딩하지 않고 테마에 맞출 때 쓴다 |
| `mr.http_post(url, body[, content_type])` | 본문, 상태, 사유 | POST 요청. 응답 본문 최대 4 KiB, 성공이면 사유 `nil`. `content_type` 기본 `"application/json"`, `body` 상한 **8 KiB**(넘으면 `nil, 0, "body too large (max 8192)"`), 타임아웃 10초, 리다이렉트 최대 3회(307/308 POST 유지, 301/302/303 GET 전환), 종료 요청 시 `E_EXIT` |
| `mr.json_decode(str)` | 값 또는 `nil, 사유` | 경량 C JSON 파서. 테이블·문자열·숫자·불리언·`nil` 로 돌려준다. 입력 상한 **16 KiB**, 중첩 **16단계**, 실패 시 `nil, "json: ..."` (`pcall` 안전) |

- **2.2.10 오류 화면:** 7장 참고 — 4테마 카드 디자인, `위치`·`코드`·`내용` 세 줄, 라디오 소리 유지, 새 버튼 입력으로만 닫힘.
- **2.2.10 `mr.http_get()` 종료:** `http_get` / `http_post` 도중 길게 눌러 애드온을 나가면 빈 본문 대신 `E_EXIT` 로 깔끔하게 끝납니다(가짜 `E_RUNTIME` 오류 화면 방지).

## 12. 2.2.12에서 추가된 기능 — `-- @hold`, 애드온 웹 페이지, (실험) 외부 I²S 오디오

### 12.1 `-- @hold` — 길게 누름을 직접 처리하기

- 기본은 그대로 **길게 누름 = 애드온 즉시 종료**입니다. 동작은 바뀌지 않았습니다.
- 파일 맨 위 주석 블록의 줄 맨 앞에 `-- @hold` 를 선언하면(규칙은 `-- @wifi` 와 같습니다) 길게 누름이 자동 종료를 하지 않고 `mr.poll_input()` 큐에 `"long"` 이벤트로 들어옵니다. 이때는 **애드온이 직접 종료(`mr.exit()` 또는 `main()` 에서 `return`)를 구현해야 합니다** — 없으면 스스로 끝날 때까지 길게 눌러도 빠져나갈 수 없습니다(전원 버튼·시스템 종료는 그대로 동작).
- `-- @hold` 를 쓰지 않은 애드온은 100% 이전과 같습니다.

```lua
-- @name Hold demo
-- @hold

while true do
  local ev = mr.poll_input()
  if ev == "long" then mr.exit() end   -- 필수: 직접 종료
  mr.sleep(33)
end
```

### 12.2 애드온 전용 웹 페이지 — `mr.web_html` / `mr.web_json` / `mr.web_url`

실행 중인 애드온이 폰·PC 브라우저용 HTML 과 JSON 을 라디오 웹 서버로 제공합니다. 같은 네트워크의 브라우저에서 `http://<라디오 IP>/addon` 을 열면 됩니다. 기존 웹 화면처럼 **HTTP Basic Auth 를 그대로 상속**하고 응답은 모두 `Cache-Control: no-store`, Root 는 필요 없습니다.

| API | 돌려주는 값 | 한 줄 설명 |
|---|---|---|
| `mr.web_html(html)` | `true` 또는 `false, 사유` | `GET /addon` 으로 서빌할 HTML(UTF-8, `text/html; charset=utf-8`)을 PSRAM 에 복사한다. 상한 **64 KiB** — 넘으면 `false, "html too large (max 65536)"`. `nil`/빈 문자열이면 지운다 |
| `mr.web_json(tbl_or_str)` | `true` 또는 `false, 사유` | `GET /addon/data` 로 서빌할 JSON(`application/json`)을 PSRAM 에 복사한다. 테이블이면 직렬화(문자열·숫자·불리언·배열·객체, 중첩 12단계·순환 참조 거부), 문자열이면 그대로. 상한 **8 KiB** — 넘으면 `false, "json too large (max 8192)"`. `nil`/빈 문자열이면 지운다 |
| `mr.web_url()` | 문자열 또는 `nil` | `"http://<IP>/addon"`. Wi-Fi 가 꺼져 있으면 `nil` |

- 페이지와 JSON 은 **애드온이 실행 중일 때만** 존재합니다. 애드온이 끝나거나 오류로 종료되면 자동으로 해제되고(메모리 누수·잔상 없음), 그 뒤 `GET /addon` 은 `No add-on web page active` 상태 페이지를, `GET /addon/data` 는 `{"ok":false,"error":"no add-on json"}` 를 돌려줍니다.
- 페이지 안에서는 기존 웹 API(`/api/status`, `/api/cmd`, `/api/presets`, …)를 그대로 쓸 수 있습니다(같은 출처).
- 예제: [`v2/docs/fox_websdr.lua`](../v2/docs/fox_websdr.lua) — 60 fps 캔버스 RSSI 워터폴, 실시간 RSSI/SNR, 주파수·밴드·모드 조작, 현재 주파수로 맞춘 `Listen on KiwiSDR ↗` 버튼을 제공하는 `-- @wifi` · `-- @hold` 애드온입니다.

### 12.3 외부 I²S DAC · HTTP MP3 — `mr.audio_*` (EXPERIMENTAL · 하드웨어 미검증, 기본 OFF)

> **EXPERIMENTAL / UNVERIFIED ON HARDWARE.** 순정 ATS-Mini 의 소리는 SI4732 아날로그 경로뿐이라 외부 I²S DAC(MAX98357A 등) 재생은 **실기에서 검증되지 않았습니다**(이론·호스트 테스트만). 기본값은 **OFF** 이고 핀이 `-1` 인 동안에는 I²S 주변장치·스트림 태스크·DMA 메모리를 전혀 만들지 않습니다(순정 동작·RAM 영향 0).

- 켜기: 설정 웹 화면(System ▸ Settings 의 *EXTERNAL I2S DAC*) 또는 `POST /api/settings` 로 `i2s_bclk`, `i2s_lrc`, `i2s_dout` 세 핀을 저장합니다(NVS `foxclover` 네임스페이스의 `i2sbclk`·`i2slrc`·`i2sdout`, 기본 -1). 세 값 모두 `-1` 이면 꺼진 상태입니다.
- 핀은 서로 달라야 하고 LCD·SI4732(I²C/리셋)·엔코더·전원/앰프 제어·배터리 ADC·USB Serial/JTAG·옥탈 PSRAM·UART0·부트 스트랩 핀과 겹치면 400 으로 거부됩니다(ESP32-S3 에 없는 22~25 도 거부). 잘못된 핀은 저장되지 않습니다.
- 핀이 저장돼 있어도 애드온이 `mr.audio_play()` 를 부를 때만 I²S 를 열고, 애드온이 끝나면 I²S 는 자동으로 닫혀 `"off"` 로 돌아갑니다.
- 내부 버퍼: 스트림 RX 4096 B / TX 2048 B, MP3 디코드는 `minimp3`, 출력은 16-bit 스테레오 I²S(샘플레이트 자동 전환).

| API | 돌려주는 값 | 한 줄 설명 |
|---|---|---|
| `mr.audio_play(url)` | `true` 또는 `false, 사유` | HTTP/HTTPS MP3 스트림(ICECAST 포함) 재생 시작. 실패 예: `"I2S DAC not configured (pins -1)"`, `"i2s init failed"`, `"stream task create failed"` |
| `mr.audio_stop()` | — | 재생 정지. 상태는 `"idle"`(I²S 가 열려 있으면) 또는 `"off"` 로 돌아가고 오류를 지운다 |
| `mr.audio_vol(0..100)` | — | 소프트웨어 게인(0~100). 예전 이름 `mr.audio_volume(pct)` 도 그대로 동작한다 |
| `mr.audio_state()` | 상태 문자열 + (오류가 있으면) 사유 또는 `nil` | `"off" \| "idle" \| "connecting" \| "playing" \| "error"` |
| `mr.audio_active()` | bool | 실제로 스트림 태스크가 돌고 있으면 `true` |
| `mr.i2s_setup(bclk, lrck, din[, mclk, rate])` | `true` 또는 실패 시 `audio_state()` 가 `"error"` + 사유 | **Root 전용** — 저장된 핀 설정 없이 직접 I²S 를 연다. 핀 충돌 검사는 같다 |

- 상태 흐름: `off` → `idle`(I²S 준비) → `connecting` → `playing` → (정지) `idle` / (실패) `error`.
- **2.2.12 핫픽스:** SI4732 I²C 접근에 재귀 뮤텍스가 들어가 애드온의 잦은 `mr.get_rssi()` / `mr.get_snr()` 폴링과 웹 명령이 겹쳐도 칩이 멈추지 않습니다. `-- @wifi` 애드온 종료 시 Wi-Fi 복원과 음소거 복원도 정리됐습니다.

## 참고

- API 문서: [`v2/docs/lua-api.md`](../v2/docs/lua-api.md) (English: [`v2/docs/lua-api.en.md`](../v2/docs/lua-api.en.md))
- 글꼴 규격: [`v2/docs/ui.md`](../v2/docs/ui.md) (Typography & icons)
- 언어팩: [`example-lang-packs/GUIDE.ko.md`](../example-lang-packs/GUIDE.ko.md)
- 펌웨어 소스: `v2/components/display/display.cpp` + `scroll_rect_math.h` (명령 큐, 스크롤), `v2/main/lua_mr.c` (Lua 바인딩), `v2/main/addons.c` (태스크 스택, 스크립트 상한, 종료 복원), `v2/main/addon_web.c` (애드온 웹 페이지 버퍼), `v2/main/main.c` (30 fps 애드온 페이싱), `v2/main/adc_theory.h` (ADC2 샘플러 경계)
