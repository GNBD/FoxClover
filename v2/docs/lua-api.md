# FoxClover v2.2.13 — Lua 애드온 API (`mr` 모듈)

한국어 · [English](lua-api.en.md)

`/flash` 어디에 있든 `.lua` 파일 하나를 Lua 5.4.7 로 실행한다. 애드온은 `mr`
테이블 하나로 라디오·화면·입력·파일을 다루고, `Root` 를 켜면 SI4732
프로퍼티·GPIO·I²C 까지 만질 수 있다.

- 화면: 320×170 RGB565, 좌표는 픽셀, 색은 `mr.COLOR_*` 또는 `mr.rgb(r,g,b)`
- 애드온은 **실행형(app) 하나뿐**이다. 실행하는 동안 다른 기능(BLE·
  Wi-Fi·음원)은 멈춰 애드온이 화면과 입력을 독점하고, 끝나면 메인 라디오로
  돌아온다.
- 애드온 하나 = FreeRTOS 태스크 하나. **Lua 힙과 스크립트 버퍼는 PSRAM**,
  **태스크 스택(16 KiB, 실패 시 12 KiB → 10 KiB)은 내부 RAM** 에서 잡고
  끝날 때 전부 돌려준다. 스택을 PSRAM 에 두면 LittleFS/NVS/Wi-Fi 처럼 SPI
  플래시 캐시를 내리는 호출에서 바로 패닉하므로 내부 RAM 을 쓴다. 실행 중이
  아닐 때 애드온이 쓰는 메모리는 상태 플래그 몇 바이트뿐이다. 이전 애드온
  태스크의 스택이 실제로 회수될 때까지 최대 400 ms 기다린 뒤 새 태스크를
  만든다(`LOW MEM: task` 완화).
- 스크립트 파일 상한 **512 KiB** (2.2.10: 128 KiB → 512 KiB, 그 이상은 실행되지 않는다).
  실행할 때는 상한만큼 통째로 잡지 않고 **실제 파일 크기 + 1 B** 만 PSRAM 에서 할당하며, 메모리가 부족하면 `E_NOMEM` 으로 깔끔히 실패한다.
- Lua 힙 상한 **2 MiB** (2.2.10: 1 MiB → 2 MiB, PSRAM 전용, 내부 RAM 폴백 없음).
- 화면 지연 명령 큐 **2048개 / 16,384자** (2.2.5 에서 512개 / 8,192자 → 확장,
  둘 다 PSRAM) — 그리기 명령은 한 번에 약 140–150개 안쪽으로 나눠 보내는
  편이 좋다. 워터폴처럼 큰 사각형을 한 칸씩 미는 작업은 `mr.scroll_rect()`
  한 명령으로 처리한다. 큐가 가득 차 버린 명령 수는 `mr.disp_dropped()` 로
  읽고, `mr.flush(true)` 로 패널 전송이 끝날 때까지 기다릴 수 있다(4장).
- 쓸 수 있는 표준 라이브러리는 `base`, `table`, `string`, `math`, `utf8` 다.
- 한 번 실행에 8,000,000 명령까지 돈다. 넘으면 `E_BUDGET` 오류로 끝난다.

---

## 1. 애드온 파일

```lua
-- @name Signal meter

function main()
  ...
end
```

| 헤더 | 뜻 |
|---|---|
| `-- @wifi` | 네트워크가 필요하다는 선언. 실행할 때 Wi-Fi 만 살려 둔다 (7장) |
| `-- @name 이름` | 언어팩에서 쓰는 이름 (9장). 애드온은 파일 이름이 곧 이름이다 |
| `-- @hold` | 2.2.12: 길게 누름으로 애드온을 닫지 않고 `"long"` 입력 이벤트로 넘긴다. **선언한 애드온은 직접 종료(`mr.exit()` / `return`)를 구현해야 한다.** 선언하지 않으면(기본) 지금까지처럼 길게 누름 = 즉시 종료 |

- 파일 본문을 먼저 실행하고, 전역 `main` 이 함수면 이어서 한 번 부른다.
- 헤더는 파일 맨 위 주석 블록에서만 읽는다. `-- @wifi` · `-- @hold` 는 그 블록
  안에서 줄 맨 앞에 있어야 인식된다.
- 상주형 진입점(`on_tick()` 같은 것)은 없다. 애드온은 실행형 하나뿐이다.

### 넣고 실행하는 법

1. **파일 관리자** (Settings ▸ Files): `/flash` 어디에든 `.lua` 를 두고, 목록에서
   그 파일을 고르면 `Run / Language pack / Back` 선택 시트가 뜬다.
   설치·이동 과정이 없다.
   - `Run` : `Unknown sources` 를 확인한 뒤 그 자리에서 실행
   - `Language pack` : `/flash/lang/<코드>.lua` 로 설치 (9장)
2. **웹 파일 API** (`/files` 페이지, `/api/addons` 목록): `.lua` 업로드 후 `Run`.
3. **USB-Serial/JTAG 콘솔** — 터미널에서:

   ```
   mrput addons/hello.lua
   -- @name Hello
   function main()
     mr.clear(mr.COLOR_BG)
     mr.text(20, 60, "hello", mr.COLOR_TEXT, 15)
     mr.flush()
     mr.sleep(2000)
   end
   mrend
   ```

   - `mrls [dir]` : 목록, `mrdel <path>` : 삭제
   - `mraddon <이름>.lua` : `/flash/addons/<이름>.lua` 실행
   - `mrscreen files|lang|radio|menu` : 해당 화면 열기(개발용)
   - `mrwifi [scan]` : Wi-Fi 진단, `mrcrash` : 패닉/오류 화면 경로 확인(개발용)
   - 경로는 `/flash` 밖으로 나갈 수 없다.
4. 첫 부팅 때 `/flash/addons` 에 내장 Fox 애드온 **6개**가 설치되고, 빈
   `/flash/lang` 폴더가 자동으로 만들어진다. 내장 6개는 `fox_morse.lua`,
   `fox_clover_catch.lua`, `fox_breaker.lua`, `fox_snake.lua`,
   `fox_weather_dx.lua`, `fox_spectrum.lua` (펌웨어 플래시에 상수로 들어 있어
   내부 RAM 추가 사용 0 B)이고 `.trust` 에 CRC 가 등록된다. 기존
   `/flash/addons` 의 사용자 `.lua` 파일은 건드리지 않는다. 내장 5개국(EN·KO·
   RU·DE·PT)은 펌웨어에 들어 있어 파일이 필요 없고, 예제 언어팩은
   `example-lang-packs/` 에 있다.
5. **Settings ▸ Add-ons ▸ Get Add-ons** (2.2.3) — FoxClover 저장소의 공식
   카탈로그(`example-addons/index.json`) 목록을 받아 항목을 눌러 설치한다.
   다운로드는 네이티브 C 만 수행한다(Lua 는 `/flash` 읽기 전용 그대로).
   - 허용 주소는 `https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/`
     아래의 `index.json` 과 검증된 `<파일명>.lua` 뿐이다. 리다이렉트도 같은
     경로 안일 때만 따라간다.
   - TLS 는 ESP-IDF 인증서 번들(`esp_crt_bundle_attach`)로 검증한다.
   - 크기 상한: 카탈로그 32 KiB, 스크립트 512 KiB (`ADDON_SCRIPT_MAX`).
   - `index.json` 의 `sha256` 을 mbedTLS SHA-256 으로 대조해 다르면 버린다.
   - 일치할 때만 임시 파일 → rename 으로 `/flash/addons/<파일명>` 에 설치하고
     그 CRC 를 `.trust` 에 등록한다. **다운로드 직후 자동 실행하지 않는다.**
   - 이미 있으면 `Installed` 로 표시되고 다시 받을 수 있다. Wi-Fi 가 꺼져
     있으면 저장된 AP(또는 선택된 SSID)로 STA 를 올려 시도하고, Get Add-ons
     화면에 머무는 동안에는 Wi-Fi 를 유지해 목록 새로고침과 여러 항목 설치가
     매번 껶다 켜지지 않는다. 화면을 나갈 때 원래대로 끈다. 연결할 Wi-Fi 가
     하나도 없으면 `Wi-Fi is off` 안내를 띄운다. 모든 버버는 PSRAM 에서
     잡고 성공·HTTP 오류·크기 초과·SHA 불일치·메모리 부족·취소 경로에서 모두
     해제한다.
6. **Settings ▸ Add-ons 목록** (2.2.13) — `/flash/addons` 의 `.lua` 를 최대 **64개**까지
   보여 준다(`ADDONS_MENU_MAX` 32 → 64). 항목을 누르면 6줄 동작 시트가 열린다:
   `Run` (기본 선택 — 두 번 누르면 바로 실행) / `Auto-run ON·OFF` / `Pin·Unpin` /
   `Rename` (키패드 입력 후 한 번 더 확인, `.lua` 확장자 유지·중복 차단) /
   `Delete` (한 번 더 확인) / `Back` (길게 누르기로도 닫기).
   - `Auto-run`: 부팅 자동실행 애드온은 **최대 1개**(`/flash/addons/.autorun`).
     다른 항목에서 켜면 기존 지정이 자동 교체된다. 스플래시·라디오 초기화·
     `setup_mode()` 가 모두 끝난 뒤 부팅 최초 1회만 실행되고, 끝나면 라디오 화면으로
     돌아오며 설정은 유지된다. `Unknown sources`/`trust`/`-- @wifi` 검사는 일반 실행과
     동일하다. **이번 부팅만 건너뛰기**: 비정상 재부팅(패닉·WDT·브라운아웃) 또는
     coredump 가 있던 직후, 부팅 중 `RECOVERY` 메뉴에서 `CONTINUE BOOT` 를 고른 경우.
   - `Pin`: 핀된 항목은 맨 위에 모아 보여 주고(각 그룹 안은 알파벳순), 이름 앞에 `*`
     표식이 붙는다. 목록은 `/flash/addons/.pins` 에 저장된다.
   - `Rename`/`Delete` 는 `Auto-run`·`Pin`·`.trust`·저장소(`.data/<stem>.kv`) 를 함께
     갱신/정리한다.
   - **Add-on Settings** (2.2.13) 는 `Unknown sources` · `Root` · `Auto-run` (현재 지정
     이름 표시, 누르면 해제) · `Back` 4줄이다.

---

## 2. 권한 — `Unknown sources` 와 `Root`

두 토글은 Settings ▸ Add-ons ▸ Add-on Settings 에 있고 NVS 에 저장된다.
같은 Add-ons 화면 맨 위의 **Get Add-ons** (2.2.3) 는 공식 저장소 카탈로그에서
받은 항목을 크기·SHA-256 검증 후 신뢰 목록(`.trust`)에 자동 등록한다.

| 단계 | 동작 |
|---|---|
| `Unknown sources` OFF | 펌웨어가 심은 예제(첫-party)만 실행. 다른 `.lua` 는 `Unknown sources is off` 토스트와 함께 차단 |
| `Unknown sources` ON, `Root` OFF | 모든 애드온 실행 + 상태 읽기 + 기본 라디오 제어 + 화면/입력 + `/flash/addons` 목록·읽기 |
| `Root` ON | 위 전부 + `si_set_prop`, GPIO, I²C, I²S(오디오), 밝기, 설정 저장, 전원, `/flash` 전체 읽기 |

- 첫-party 판정은 `/flash/addons/.trust` 의 CRC 목록과 파일 CRC 비교.
- Root 전용 API 를 부르면 `nil, "root required: <api>"` 를 돌려주고
  `Root required` 토스트를 띄운다. 스크립트는 계속 실행된다.
- 2.2.5 부터 `mr.i2s_setup()` 도 Root 전용이다(I²S 핀을 직접 여는 하드웨어
  접근). Root 가 꺼져 있으면 `nil, "root required: i2s_setup"` 을 돌려준다.
- `mr.store_get()` / `mr.store_set()`(애드온별 격리 저장소)은 **Root 없이**
  동작한다. 애드온마다 자기 파일 하나(`/flash/addons/.data/<파일명>.kv`)만
  쓰므로 다른 애드온이나 `/flash` 의 다른 파일에는 닿지 않는다(6장).
- 점(`.`)으로 시작하는 파일과 `/flash/addons` 밖 경로는 Root 전용이다.
- **eFuse·Secure Boot·Flash Encryption 은 API 로도 열지 않는다.** 어떤 함수도
  그쪽을 건드리지 않는다.

---

## 3. 라디오 (일반 권한)

| 함수 | 반환 | 설명 |
|---|---|---|
| `mr.get_freq()` | Hz | 현재 주파수 |
| `mr.set_freq(hz)` | Hz | 현재 대역 안으로 잘라 이동 |
| `mr.get_band()` | 인덱스, 이름 | 예: `0, "VHF"` |
| `mr.get_band_name()` | 문자열 | |
| `mr.set_band(idx)` | 인덱스, 이름 | 그 대역의 마지막 주파수로 이동 |
| `mr.get_mode()` | 인덱스, 배지 | `0,"FM" 1,"AM" 2,"LSB" 3,"USB"` |
| `mr.set_mode(v)` | 인덱스, 배지 | 숫자 또는 `"FM"/"AM"/"LSB"/"USB"` |
| `mr.get_vol()` / `mr.set_vol(v)` | 0~63 | |
| `mr.get_rssi()` / `mr.get_snr()` | dBµV / dB | 애드온 문맥에서는 실행 중 라이브 값 (20 ms 캐시). 아직 측정 전이면 0 |
| `mr.read_rsq()` | `{rssi=, snr=, valid=, freq_hz=}` | 2.2.1: 라이브 RSQ 1회 읽기 (20 ms 캐시). 주파수를 바꾸면 캐시가 즉시 비워져 새 주파수 값을 돌려준다 |
| `mr.get_eibi()` | `{name=, country=, site=, lang=, target=}` 또는 `nil` | 2.2.1: 현재 주파수·모드·시각의 EiBi 방송 정보. DB 없음 / 시계 미설정 / FM / 일치 없음이면 `nil` |
| `mr.get_time()` | `{set=, hour=, min=, sec=, year=, mon=, day=, wday=, utc_hour=, utc_min=, utc_sec=, epoch=}` | 2.2.1: 로컬·UTC 시각. 시계가 맞춰지지 않았으면 `set=false` 와 0 값 |
| `mr.seek(dir)` | Hz | `true` 다음, `false` 이전. 탐색 중이면 `nil, "seek busy"` |
| `mr.get_step()` / `mr.set_step(v)` | Hz | Hz 값 또는 표 인덱스 |
| `mr.get_bw()` / `mr.set_bw(idx)` | 인덱스 | 모드별 대역폭 표 |
| `mr.get_bfo()` / `mr.set_bfo(hz)` | ±5000 Hz | SSB 에서만 적용 |
| `mr.scan_ats()` | 저장 개수 | FM 대역 자동 저장(끝날 때까지 블록). FM 이 아니면 `nil, "FM only"`, 시간 초과면 `nil, "timeout"` |
| `mr.get_mute()` / `mr.set_mute(b)` | bool | 2.2.1: `true` = 음소거. `get_mute()` 는 칩의 RX_HARD_MUTE 실제 값(좌극성 수정) |
| `mr.get_agc()` / `mr.set_agc(idx)` | −1 = AUTO, 0~26 (FM) / 0~37 (AM·SSB) | 고정 이득 (AGC OFF) |
| `mr.get_avc()` / `mr.set_avc(db)` | 12~90 | |
| `mr.get_softmute()` / `mr.set_softmute(db)` | 0~63 | |
| `mr.get_deemph()` / `mr.set_deemph(v)` | 75 또는 50 | `75`, `50`, `true`, `false` |
| `mr.get_stereo()` / `mr.set_stereo(b)` | bool | `false` = 모노 고정 |
| `mr.get_rds()` | PS, RT | FM 이 아니거나 PS 를 못 받았으면 `nil, nil` |
| `mr.get_batt()` | mV, % | 배터리를 못 읽으면 `nil` |
| `mr.get_band_range()` | `min_hz, max_hz, step_hz` | 2.2.2: 현재 대역의 시작·끝·기본 스텝(Hz) |
| `mr.get_lang()` | 문자열 | 2.2.2: 현재 언어 코드 (`"en"`, `"ko"`, `"ru"`, `"de"`, `"pt"`, 외부 팩 코드) |
| `mr.get_location()` | `{lat=, lon=, name=}` | 2.2.2: 기기에 저장된 날씨/위치 설정. `"lat,lon"` 은 그대로, 도시 이름은 마지막으로 찾은 좌표, 비어 있으면 서울 기본값 |
| `mr.get_solar()` | `{sfi=, kp=, r=, s=, g=, pm10=, pm25=, ok=}` | 2.2.2: 캐시된 우주날씨·대기질 값만 읽는다. **Wi-Fi 를 켜거나 새로 받지 않는다**. `ok` = SFI 또는 Kp 있음 |

### 프리셋

| 함수 | 설명 |
|---|---|
| `mr.preset_count()` | 전체 칸 수, 사용 중인 개수 |
| `mr.preset_get(i)` | `{hz=, band=, mode=, name=}` 또는 nil (i는 1부터) |
| `mr.preset_save(i, name)` | 현재 주파수 저장 (name 은 생략 가능) |
| `mr.preset_recall(i)` | 호출 후 이동한 Hz, 빈 칸이면 nil |

### SI4732 / 표시·시스템

| 함수 | 권한 | 설명 |
|---|---|---|
| `mr.si_get_prop(prop)` | 일반 | 16비트 프로퍼티 읽기 (라디오 미감지면 nil) |
| `mr.si_set_prop(prop, val)` | **Root** | AN332 프로퍼티 직접 쓰기 → bool |
| `mr.get_brightness()` | 일반 | 10~100 % |
| `mr.set_brightness(pct)` | **Root** | 백라이트 (10~100 으로 자름) |
| `mr.get_theme()` / `mr.set_theme(v)` | 일반 | 아래 표 참고 |
| `mr.save_settings()` | **Root** | 지금 값을 즉시 저장 (플래시 쓰기는 메인 루프가 한다) |
| `mr.power_off()` | **Root** | 앰프·라디오·백라이트 OFF |
| `mr.adc_sample(pin[, count, rate_hz])` | **Root** | **EXPERIMENTAL / UNVERIFIED (이론·호스트 테스트만)** — 아래 9.1 참고 |

테마 번호: `0`(또는 `3`) Light, `1` Black, `2` White, `4` Dark, `5` Green,
`7` Blue, `8` Amber, `9` Coral. `6` 은 커스텀 레이아웃 전용이라 애드온에서는
거부한다.

---

## 4. 화면 (실행형 전용)

| 함수 | 설명 |
|---|---|
| `mr.clear(color)` | 화면 채우기 |
| `mr.rect(x,y,w,h,color[,r])` | 사각형 (`r>0` 이면 둥글게) |
| `mr.text(x,y,s,color[,size])` | 글자. 왼쪽 위 기준, 배경은 화면 배경색 |
| `mr.line(x1,y1,x2,y2,color)` | 직선 |
| `mr.circle(cx,cy,r,color)` / `mr.fill_circle(cx,cy,r,color)` | 원 |
| `mr.pixel(x,y,color)` | 점 |
| `mr.toast(msg)` | 화면 아래 알림 (그리기 권한 없이도 됨) |
| `mr.flush([sync])` | 그린 부분을 패널로 전송. 인자 없음/`false` 는 이전과 같은 비동기(즉시 반환). 2.2.5: `true` 면 이 호출 전에 쌓인 명령이 실제로 패널까지 나갈 때까지 기다린다(최대 **150 ms**, 종료 요청 시 즉시 빠짐). 끝까지 전송되면 `true`, 시간 초과/종료면 `false` 반환 |
| `mr.disp_dropped()` | 2.2.5: 화면 명령 큐가 가득 차 버린 그리기 요청 수(정수). 워터폴·스펙트럼처럼 자주 그릴 때 스스로 진단해 프레임을 줄이는 데 쓴다 |
| `mr.scroll_rect(x,y,w,h,dx,dy[,fill])` | 2.2.2: 사각형 안의 픽셀을 `(dx,dy)` 만큼 밀고 빈 곳을 `fill`(기본 `COLOR_BG`)로 채운다. 화면 밖은 잘리고, `abs(dx)>=w` 또는 `abs(dy)>=h` 면 사각형 전체를 채운다. 지연 명령 **1개**로 처리한다(워터폴용) |
| `mr.text_w(s[,sz])` | 2.2.2: `mr.text()` 와 같은 글꼴 단계(`sz<=8` TINY, `9..25` SMALL, `>=26` LARGE)로 렌더링했을 때의 픽셀 폭. 한글·키릴 넓은 글자 포함 |
| `mr.bitmap(x,y,w,h,data[,fg[,bg]])` | 2.2.10: **1비트 스프라이트**를 지연 명령 **1개**로 그린다. `data` 는 행 우선 MSB-first, 행마다 `(w+7)/8` 바이트(총 `((w+7)/8)*h` 바이트 이상). 비트 1 = `fg`(기본 `COLOR_TEXT`), 0 = `bg`(기본 `COLOR_BG`). `w<=320, h<=170`, 데이터가 짧으면 pcall 가능한 Lua 오류 |
| `mr.get_palette()` | 2.2.10: 현재 활성 테마의 RGB565 색 표 `{bg, panel, cell, hl, hsel, line, track, fg, muted, accent, accent_hi, gold, ok, warn, red, blue, alt, on_accent}`. 애드온이 색을 하드코딩하지 않고 테마에 맞출 수 있다 |

`size`: `8` 이하 = 작은 글자(8px), `26` 이상 = 큰 글자(32px), 그 사이는 보통
글자(16px). 기본값은 15(보통 글자).

색: `mr.COLOR_BG, COLOR_CARD, COLOR_CHIP, COLOR_TEXT, COLOR_TEXT2,
COLOR_TEXT3, COLOR_ACCENT, COLOR_LINE, COLOR_TRACK, COLOR_GREEN,
COLOR_ORANGE, COLOR_RED, COLOR_WHITE, COLOR_BLACK`
크기: `mr.SCREEN_W` (320), `mr.SCREEN_H` (170), `mr.rgb(r,g,b)`.

애드온은 화면 소유 태스크가 아니다. 그리기 호출은 큐에 쌓이고 메인 루프가
실제로 그리므로, 한 프레임을 그린 뒤에는 `mr.flush()` 를 부르고 잠깐 쉬어
주는 편이 좋다.

---

## 5. 입력·시간

| 함수 | 설명 |
|---|---|
| `mr.poll_input()` | `"left"`, `"right"`, `"click"`, `"long"`, 없으면 `nil`. 두 번째 값은 좌우이면 −1/+1, 나머지는 0. **기다리지 않는다** |
| `mr.input_text(prompt[, default])` | 펌웨어 공용 4×10 쿼티 키보드로 문자열 입력. 확정하면 문자열, 길게 누르거나 60초가 지나면 `nil` |
| `mr.millis()` | 부팅 후 ms |
| `mr.sleep(ms)` | 잠자기(최대 600000). 그동안 다른 작업은 계속 돈다 |
| `mr.exit()` | 애드온 종료 |
| `mr.log(msg)` | 시리얼 로그에 남긴다 (`addon: <파일>: <msg>`) |

`mr.input_text` 는 펌웨어가 쓰는 그 키보드다: 4행 10열 쿼티(`1234567890`,
`qwertyuiop`, `asdfghjkl-`, `zxcvbnm._/`), 소문자/대문자(`aA`), 기호(`!@#`),
DEL, SPC, OK, 길게 누르면 취소. 입력 길이는 64자까지다.

**길게 누르기는 기본적으로 애드온을 닫는다.** (키보드가 떠 있을 때는 그
키보드를 먼저 취소한다.) 2.2.12 부터 파일 맨 위에 `-- @hold` 를 선언하면
길게 누름이 자동 종료를 하지 않고 `mr.poll_input()` 큐에 `"long"` 이벤트로
들어간다. 이때는 **애드온이 직접 수동 종료(`mr.exit()` 또는 `return`)를
만들어야 한다** — 없으면 애드온이 스스로 끝날 때까지 길게 눌러도 빠져나갈 수
없다(전원 버튼·시스템 종료는 그대로 동작). `-- @hold` 를 쓰지 않은 기존
애드온은 100% 이전과 같이 동작한다.

```lua
-- @name Hold demo
-- @hold

while true do
  local ev = mr.poll_input()
  if ev == "long" then mr.exit() end   -- 필수: 직접 종료
  mr.sleep(100)
end
```

```lua
-- @name My app

while true do
  mr.clear(mr.COLOR_BG)
  mr.text(10, 10, "RSSI " .. mr.get_rssi(), mr.COLOR_TEXT, 15)
  mr.flush()
  local ev = mr.poll_input()
  if ev == "long" then mr.exit() end
  mr.sleep(200)
end
```

이름을 하나 물어보고 화면에 쓰는 예:

```lua
-- @name Ask a name

function main()
  local name = mr.input_text("CALLSIGN", "")
  mr.clear(mr.COLOR_BG)
  mr.text(20, 60, name or "(cancelled)", mr.COLOR_TEXT, 15)
  mr.flush()
  mr.sleep(3000)
end
```

### 5.1 더블 클릭(350 ms) — `mr.millis()` 로 Lua 에서 구현하기

펌웨어의 인코더 버튼 이벤트는 `left` · `right` · `click` · `long` 4종뿐이다.
**네이티브 `double` 이벤트는 일부러 넣지 않았다** — 클릭 응답에 지연이 생기면
튜닝·메뉴 조작이 굼떠지기 때문이다(짧게 누르면 즉시 `click`). 더블 클릭이
필요한 애드온은 `mr.millis()` 시각으로 직접 만든다:

```lua
-- 더블 클릭 판정: 같은 자리에서 350 ms 안에 "click" 이 두 번 오면 실행
local last_click = -100000
local last_x, last_y = -1, -1

local function poll_double()
  local ev, dir = mr.poll_input()
  if ev == "click" then
    local t = mr.millis()
    local x = mr.get_freq() / 1000
    if last_x == x and (t - last_click) <= 350 then
      last_click = -100000              -- 두 번째 클릭 소비
      return true                       -- 필요 없으면 이번 클릭은 버리기
    end
    last_click = t                      -- 첫 클릭: 보통 클릭 동작을 여기서 처리
    last_x = x
  end
  return false
end
```

- 단위는 ms, `mr.millis()` 는 부팅 후 경과 시간이다(약 49.7일마다 한 바퀴
  도므로 `(t - last_click) <= 350` 처럼 차이로 비교한다).
- 첫 클릭의 동작(예: 채널 이동)을 즉시 실행하지 않으려면 350 ms 기다린 뒤
  두 번째 클릭이 없을 때 실행하도록 작은 상태 기계를 만들면 된다.
- `mr.sleep(10)`·`mr.sleep(20)` 루프 안에서 `mr.poll_input()` 을 계속 불러야
  입력을 놓치지 않는다.

### 5.2 Lua 5.4.7 · `LUA_32BITS=1` 주의사항

펌웨어의 Lua 는 **5.4.7**, `LUA_32BITS=1` 로 빌드된다. 32비트수(`lua_Integer`
= int32, `lua_Number` = float)라서 큰 정수(±2,147,483,647 밖)나 7자리 넘는
소수 정밀도는 기대하지 말 것. 표준 라이브러리는 `base`, `table`, `string`,
`math`, `utf8` 만 열려 있고(`os`, `io`, `package`, `debug` 없음),
`LUA_COMPAT_MATHLIB` 가 꺼져 있어 **옛 수학 함수가 빠져 있다**:

| 있는 것 | 없는 것 (쓰지 말 것) | 대신 |
|---|---|---|
| `math.atan(y, x)` | `math.atan2` | `math.atan(y, x)` — 2인자 `atan` 이 `atan2` 와 같다 |
| `math.floor`, `math.ceil`, `math.abs`, `math.sqrt`, `math.sin/cos/tan`, `math.asin/acos/atan`, `math.exp`, `math.log`, `math.fmod`, `math.min/max`, `math.modf`, `math.ult` | `math.pow`, `math.cosh`, `math.sinh`, `math.tanh`, `math.log10` | `x ^ y`, 지수함수로 직접 계산 |

```lua
-- 나쁜 예 (전부 nil 호출 오류)
-- local b = math.atan2(dy, dx)
-- local r = math.pow(x, 2)

-- 좋은 예
local b = math.atan(dy, dx)      -- atan2 와 같은 결과 (-pi..pi)
local r = x * x                  -- 또는 x ^ 2
```

---

## 6. 파일 — `/flash` (읽기 전용)

경로는 `/flash` 기준 상대 경로(`"addons/x.lua"`) 또는 `/flash/...` 절대 경로.
`..` 로 `/flash` 밖으로 나갈 수 없다.

| 함수 | 설명 |
|---|---|
| `mr.fs_list([dir])` | `{{name=, size=, dir=, lua=}, ...}` (기본 `addons`) |
| `mr.fs_read(path)` | 문자열 (최대 512 KiB), 실패하면 `nil, "read failed"` |
| `mr.fs_size(path)` | 바이트, 없으면 −1 |
| `mr.fs_write(path, data[, append])` | 항상 `nil, "read-only add-on"` |
| `mr.fs_append(path, data)` | 위와 같음 |
| `mr.fs_remove(path)` | 위와 같음 |
| `mr.fs_mkdir(path)` | 위와 같음 |

애드온 자신의 스택이 PSRAM 에 있어 실행 중 플래시 쓰기가 금지돼 있다. 그래서
**애드온은 `/flash` 를 읽기만 한다.** 파일을 만들거나 고치는 일은 웹 파일
API(11장)나 파일 관리자에서 한다. 일반 권한은 `/flash/addons` 안쪽만, Root 는
`/flash` 전체를 읽는다.

### 6.1 애드온별 격리 저장소 — `mr.store_get` / `mr.store_set` (2.2.5, Root 불필요)

애드온은 `/flash` 에 쓸 수 없지만, **자기 자신만의 작은 키/값 저장소**를
가질 수 있다. Root 는 필요 없고, 파일은 `/flash/addons/.data/<파일명>.kv`
하나뿐이다. 파일 이름은 스크립트 파일 이름에서 안전한 글자(`A-Za-z0-9_-`)만
남겨 만든다 — `..`·`/`·다른 폴더가 끼어들 수 없고, 다른 애드온의 파일에도
접근할 수 없다. `.data` 폴더는 점으로 시작하므로 파일 관리자/애드온 목록에
보이지 않는다.

| 함수 | 반환 | 설명 |
|---|---|---|
| `mr.store_get(key[, default])` | 값 또는 `default`/`nil` | 키가 없으면 두 번째 인자(없으면 `nil`). 형식은 넣을 때의 문자열/숫자/불리언 그대로 |
| `mr.store_set(key, val)` | `true` 또는 `nil, 사유` | 값을 저장. `val == nil` 이면 **키 삭제**. 문자열·숫자(정수/실수)·불리언 지원 |

- **한도:** 애드온당 전체 **4096 바이트**, 키 **1~32 바이트**(`[A-Za-z0-9_.-]`),
  값 **256 바이트**. 넘으면 `nil, "store full"` / `nil, "value too large"`,
  키가 잘못되면 `nil, "invalid key"`, 지원하지 않는 형식(테이블·함수)은
  `nil, "unsupported type"`.
- **형식:** `키=type:값` 한 줄(`s:` 문자열, `n:` 숫자, `b:` 0/1)로 적는다.
  문자열의 `\`, 줄바꿈은 이스케이프해서 줄이 깨지지 않는다. JSON 파서는 없다.
- **쓰기 시점:** 실행 중에는 PSRAM 버퍼만 바꾸고, 애드온이 **끝날 때**
  (정상 종료·오류·`mr.exit()` 모두) 바뀐 게 있을 때만 딱 한 번 플래시에 쓴다.
  바뀐 값이 없으면 플래시를 건드리지 않는다(수명 보호).
- **읽기:** 첫 `store_get`/`store_set` 때 파일을 읽어 PSRAM(최대 4 KiB)에
  올린다. 파일이 없으면 빈 저장소로 시작한다.

```lua
-- @name Best frequency keeper
local best = { rssi = mr.store_get("best_rssi", 0), hz = mr.store_get("best_hz", 0) }

function main()
  local r = mr.read_rsq()
  if r.rssi > best.rssi then
    best.rssi, best.hz = r.rssi, mr.get_freq()
    mr.store_set("best_rssi", best.rssi)
    mr.store_set("best_hz", best.hz)
    mr.store_set("seen", true)
  end
  -- 키 지우기
  -- mr.store_set("seen", nil)
end
```

> 참고: 이 저장소는 `mr.store_set`/`store_get` 전용이다. `mr.fs_write()` 등
> 기존 파일 함수는 2.2.5 에서도 계속 `nil, "read-only add-on"` 이다.

---

## 7. 네트워크

| 함수 | 설명 |
|---|---|
| `mr.wifi_on([ "sta" \| "ap" ])` | Wi-Fi 를 켠다. `"ap"` 면 AP, 생략하면 STA. 저장된 AP 가 있으면 그중 가장 센 쪽으로 붙고, 없으면 AP 로 연다. 성공 여부(bool) 반환 |
| `mr.wifi_off()` | 끄기 (항상 `true`) |
| `mr.wifi_status()` | `{mode="off"\|"ap"\|"sta", ssid=, ip=, rssi=}` |
| `mr.http_get(url[, max])` | 본문 문자열, HTTP 상태, 실패 사유. Wi-Fi 가 꺼져 있으면 `nil, "Wi-Fi is off"` |
| `mr.http_post(url, body[, content_type])` | 2.2.10: POST 요청. 응답 본문(최대 4 KiB), HTTP 상태, 실패 사유(성공이면 `nil`). `content_type` 기본 `"application/json"`. `body` 상한 **8 KiB** 초과 시 `nil, 0, "body too large (max 8192)"`, 타임아웃 10초, 리다이렉트 최대 3회(307/308 은 POST 유지, 301/302/303 은 GET 전환), 종료 요청 시 즉시 중단(`E_EXIT`) |
| `mr.json_decode(str)` | 2.2.10: 경량 C JSON 파서. 테이블/문자열/숫자/불리언/`nil` 로 돌려준다. 입력 상한 **16 KiB**, 중첩 **16단계**. 실패하면 `nil, "json: ..."` (pcall 안전) |

- `max` 는 본문 상한(기본 4096, 64~**65536** 로 자름; 2.2.2 에서 16 KiB → 64 KiB). 응답 버퍼는 요청 때만 PSRAM 에 잡았다가 돌려준다.
- HTTP 무응답 타임아웃은 **10초**(`timeout_ms = 10000`, 2.2.2 에서 8초 → 10초).
- 세 번째 값은 성공이면 `nil`, 실패면 `"open failed (-1)"`, `"http 404"`,
  `"empty body"` 같은 짧은 사유다. 두 값만 받아 쓰던 스크립트도 그대로 돈다.
- `http_get` 은 URL 을 그대로 쓴다. `https://` 는 인증서 번들로 검증하고,
  TLS 버퍼는 PSRAM 에서 잡는다.
- `http_get` / `http_post` 도중 사용자가 길게 눌러 애드온을 나가면 빈 본문을
  돌려주지 않고 `E_EXIT` 로 깔끔하게 종료된다(2.2.10: 종료 시 가짜 `E_RUNTIME`
  오류 화면 방지).

```lua
-- @name json demo
local t, err = mr.json_decode('{"temp": -8, "sky": ["clear", "calm"]}')
if t then mr.log(t.sky[1] .. " " .. tostring(t.temp)) else mr.log(err) end
```

애드온은 기본적으로 **독점 모드**로 돌기 때문에 Wi-Fi·BLE 가 꺼진 상태에서
시작한다. 파일 맨 위에 `-- @wifi` 를 선언하면 실행할 때 Wi-Fi 만 켜 두고(저장된
AP 자동 연결, 없으면 AP), 실행 중에 `mr.wifi_on()` / `mr.wifi_off()` 로 직접
다룰 수도 있다. 애드온이 끝나면 실행 전 상태로 되돌린다.

```lua
-- @name Weather line
-- @wifi

function main()
  mr.wifi_on("sta")
  local body, code, why = mr.http_get("http://example.com/now.txt", 256)
  mr.clear(mr.COLOR_BG)
  mr.text(10, 20, tostring(code) .. " " .. (why or "ok"), mr.COLOR_TEXT, 15)
  mr.text(10, 40, body or "-", mr.COLOR_TEXT2, 10)
  mr.flush()
  mr.sleep(5000)
end
```

---

### 7.1 애드온 전용 웹 페이지 — `mr.web_*` (2.2.12)

실행 중인 애드온이 폰·PC 브라우저용 HTML 페이지와 JSON 을 라디오의 웹 서버로
제공한다. 라디오와 같은 네트워크의 브라우저에서 `http://<라디오 IP>/addon` 을
열면 된다. 기존 웹 관리 화면과 똑같이 **HTTP Basic Auth 를 그대로 상속**하고,
응답은 모두 `Cache-Control: no-store` 다. Root 권한은 필요 없다.

| 함수 | 설명 |
|---|---|
| `mr.web_html(html)` | `GET /addon` 으로 서빌할 HTML(UTF-8, `text/html; charset=utf-8`)을 PSRAM 에 복사해 둔다. 상한 **64 KiB** — 넘으면 `false, "html too large (max 65536)"`. `nil` 또는 빈 문자열이면 지운다 → `true` |
| `mr.web_json(tbl_or_str)` | `GET /addon/data` 로 서빌할 JSON(`application/json`)을 PSRAM 에 복사해 둔다. 테이블이면 JSON 으로 직렬화(문자열·숫자·불리언·배열·객체, 중첩 12단계·순환 참조 거부), 문자열이면 그대로. 상한 **8 KiB** — 넘으면 `false, "json too large (max 8192)"`. `nil`/빈 문자열이면 지운다 |
| `mr.web_url()` | `"http://<IP>/addon"` 문자열. Wi-Fi 가 꺼져 있으면 `nil` |
| `mr.web_poll()` | (2.2.13) 브라우저가 `POST /addon/cmd` 로 보낸 메시지 중 **가장 오래된 1건**을 문자열로 돌려준다. 큐가 비면 `nil`. 한 번에 1건씩, 최대 2 KiB |

**브라우저 → 애드온 (`POST /addon/cmd`, 2.2.13)** — 본문은 JSON 이든 일반 문자열이든
그대로 전달된다(최대 **2048 B**). 성공 `{"ok":true}`, 본문이 비거나 초과하면 `413`,
큐(8칸 × 2 KiB PSRAM 링)가 가득 차면 `503`. 기본 인증·`Cache-Control: no-store` 는
`/addon` 과 같다. 애드온이 `mr.web_poll()` 로 꺼내며, 애드온 종료·오류 시 큐도 함께
비워진다.

- 페이지와 JSON 은 **애드온이 실행 중일 때만** 존재한다. 애드온이 끝나거나
  오류로 종료되면 자동으로 모두 해제되고(메모리 누수·이전 페이지 잔상 없음)
  `GET /addon` 은 `No add-on web page active` 라는 작은 다크 상태 페이지를
  돌려준다. `GET /addon/data` 는 `{"ok":false,"error":"no add-on json"}`.
- 페이지 안에서는 기존 웹 API(`/api/status`, `/api/cmd`, `/api/presets`, …)를
  그대로 쓸 수 있다(같은 출처라 `/api/cmd` 의 same-origin 검사도 통과한다).
- 예제: `v2/docs/fox_websdr.lua` — 라디오 화면에 `http://<IP>/addon` URL 과
  실시간 RSSI/주파수를 띄우고, 브라우저에는 60 fps 캔버스 워터폴, 실시간
  RSSI/SNR, 주파수·밴드·모드 조작, 현재 주파수로 맞춘 `Listen on KiwiSDR ↗`
  버튼을 제공한다.

```lua
-- @name Web page demo
-- @wifi
-- @hold

function main()
  mr.web_html("<html><body style='background:#0B121C;color:#E8EDF5'>" ..
              "<h1>hello from the radio</h1>" ..
              "<button onclick=\"fetch('/addon/cmd',{method:'POST',body:'ping'})\">ping</button>" ..
              "</body></html>")
  mr.web_json({ rssi = mr.get_rssi(), freq = mr.get_freq() })
  while true do
    local ev = mr.poll_input()
    if ev == "long" then mr.exit() end   -- @hold: 직접 종료 (필수)
    local cmd = mr.web_poll()            -- 브라우저 버튼/텍스트 (없으면 nil)
    if cmd then mr.log("got: " .. cmd) end
    mr.web_json({ rssi = mr.get_rssi(), snr = mr.get_snr() })
    mr.sleep(500)
  end
end
```

---

## 8. 오디오 (I²S · 인터넷 라디오) — EXPERIMENTAL · UNVERIFIED

> **EXPERIMENTAL / UNVERIFIED ON HARDWARE.** 순정 ATS-Mini 의 소리는 SI4732
> 아날로그 경로뿐이라 외부 I²S DAC(MAX98357A 등) 재생은 **실기에서 검증되지
> 않았다**(이론·호스트 테스트만). 기본값은 **OFF** 이며, 핀이 `-1` 인 동안에는
> I²S 주변장치·스트림 태스크·DMA 메모리 어느 것도 만들지 않는다(순정 기기
> 동작·RAM 영향 0).

**켜는 법 (기본 OFF):** 설정 웹 화면(System ▸ Settings 의 *EXTERNAL I2S DAC*)
또는 `POST /api/settings` 로 세 핀을 저장한다. 값은 NVS(`foxclover`
네임스페이스의 `i2sbclk`·`i2slrc`·`i2sdout`)에 들어가고, 세 값 모두 `-1` 이면
꺼진 상태다.

```
GET  /api/settings  -> {"ok":true,"i2s_enabled":false,"i2s_bclk":-1,"i2s_lrc":-1,"i2s_dout":-1,"audio_state":"off","i2s_verified":false}
POST /api/settings  i2s_bclk=11&i2s_lrc=12&i2s_dout=13   (-1,-1,-1 = 끄기)
```

- 핀은 서로 달라야 하고, LCD·SI4732(I²C/리셋)·엔코더·전원/앰프 제어·배터리
  ADC·USB Serial/JTAG·옥탈 PSRAM·UART0·부트 스트랩 핀과 겹치면 400 으로
  거부된다(ESP32-S3 에 없는 22~25 도 거부). 잘못된 핀은 저장되지 않는다.
- 핀이 저장돼 있어도 애드온이 `mr.audio_play()` 를 부를 때만 I²S 를 열고,
  애드온이 끝나면 `audio_stream_release()` 가 I²S 를 닫아 다시 `"off"` 로 돌아간다.
- 내부 버퍼: 스트림 RX 4096 B / TX **2048 B**(긴 URL·Icecast 요청 줄), MP3
  디코드는 `minimp3`, 출력은 16-bit 스테레오 I²S(샘플레이트 자동 전환).

| 함수 | 설명 |
|---|---|
| `mr.audio_play(url)` | HTTP/HTTPS MP3 스트림(ICECAST 포함) 재생 시작. 성공 `true`, 실패 `false, err` (예: `"I2S DAC not configured (pins -1)"`, `"i2s init failed"`, `"stream task create failed"`). 아직 안 열렸으면 저장된 핀으로 I²S 를 연다 |
| `mr.audio_stop()` | 재생 정지. 상태는 `"idle"`(I²S 가 열려 있으면) 또는 `"off"` 로 돌아가고 오류를 지운다 |
| `mr.audio_vol(0..100)` | 소프트웨어 게인(0~100). 예전 이름 `mr.audio_volume(pct)` 도 그대로 동작한다 |
| `mr.audio_state()` | `"off" \| "idle" \| "connecting" \| "playing" \| "error"` + (오류가 있으면) 짧은 사유 문자열, 없으면 `nil` |
| `mr.audio_active()` | 실제로 스트림 태스크가 돌고 있으면 `true` |
| `mr.i2s_setup(bclk, lrck, din[, mclk, rate])` | **Root 전용** — 저장된 핀 설정 없이 직접 I²S 를 연다. 핀 충돌 검사는 같다. 성공 `true` (실패 시 `audio_state()` 가 `"error"` + 사유) |

상태 흐름: `off` (비활성/닫힘) → `idle` (I²S 준비) → `connecting` (연결 중)
→ `playing` → (정지) `idle` / (실패) `error` → `mr.audio_stop()` 또는 애드온
종료로 `idle`/`off`.

```lua
-- @name Web radio (external I2S DAC — experimental)
-- @wifi
-- @hold

function main()
  mr.wifi_on("sta")
  local ok, why = mr.audio_play("http://example.com/stream.mp3")
  if not ok then
    mr.toast("PLAY ERR: " .. tostring(why))
    mr.sleep(2000)
    return
  end
  mr.audio_vol(70)
  while true do
    local st, err = mr.audio_state()
    mr.log(st .. (err and (" " .. err) or ""))
    if st ~= "connecting" and st ~= "playing" then break end
    local ev = mr.poll_input()
    if ev == "long" then mr.exit() end
    mr.sleep(500)
  end
  mr.audio_stop()
end
```

애드온이 끝나면 재생과 I²S 는 자동으로 정리된다.

- `audio_i2s_pin_reserved()` 는 2.2.13 부터 ESP32-S3 내부 플래시 핀 **26~32** 도
  예약으로 막는다(기존 33~37 PSRAM 과 함께). I²S·RF 실험 핀으로 쓸 수 없다.

### 8.1 실험 · 잘 작동 안 함: 내부 RF/EMI 결합 멜로디 — `mr.rf_*` (2.2.13)

> **EXPERIMENTAL · 잘 작동 안 함 · Root 전용 · 기본 OFF.** 스피커 DAC 가 없는
> 순정 기기에서 케이스 내부의 빈 핀(GPIO **11~14** 중 하나)에 LW/MW/SW 대역
> 사각파 반송파를 걸고, 음정(`hz`)으로 ON/OFF(50% 구형파 OOK·AM) 변조해 AM/SW 수신기나 라디오
> 자체 안테나로 아주 약한 칩튠 멜로디가 들어오는지 보는 실험이다.
> **외부 안테나·배선 연결 금지** — 케이스 내부 극미약 결합 전용(국내 전파 관련
> 법규 준수). 다른 부하·회로에 선을 잇지 말 것.
>
> **실기 결과 (2027-01-02): 잘 작동 안 함.** LW(200 kHz)에서는 신호가 잡히지만
> **단일 하이톤 노이즈**로만 들리고 음정 구분은 되지 않는다(440/880/1500 Hz 가 같은 소리).
> 백라이트 PWM(`LEDC 타이머 0/채널 0`)과 분리해 `LEDC 타이머 1/채널 1` 로 옮긴 뒤
> 백라이트가 정상 유지되는 것은 실기에서 확인했다.

| 함수 | 설명 |
|---|---|
| `mr.rf_tone(hz, ms[, pin, carrier_hz])` | Root 전용. 단일 음: `hz` 0(쉼)·1~20000, `ms` 1~60000. `pin` 생략 시 GPIO 11~14 중 비어 있는 첫 핀. `carrier_hz` 생략/0 이면 **200000 Hz (LW)**. 성공 `true`, 실패 `nil, err` |
| `mr.rf_play(notes[, pin, carrier_hz])` | Root 전용. `notes = { {hz=440, ms=200}, {0, 100}, ... }` (위치 인자 `{hz, ms}` 도 허용), 최대 **64음**·총 600초. 비동기 재생 — Lua 태스크를 블로킹하지 않는다 |
| `mr.rf_stop()` | 반송파 정지 + LEDC 정지 + 핀을 입력(하이임피던스)으로 복원. 애드온 종료·오류 시에도 자동 정리된다 |

- 허용 핀은 **GPIO 11~14 뿐**이다. I²S TX(설정·열림)나 I²S 마이크가 쓰는 핀, 다른
  RF 반송파가 쓰는 핀과 겹치면 거부된다.
- 반송파 범위 **100 kHz ~ 30 MHz** (LW 153~279 kHz / MW 520~1710 kHz / SW 2.3~26.1 MHz
  직접 매칭). APB 80 MHz 기준 LEDC 듀티 해상도는 1~10비트로 자동 선택된다.
- 구현: LEDC 타이머 1/채널 1 PWM 반송파(백라이트 PWM 은 타이머 0/채널 0 로 분리) + `esp_timer` 원샷으로
  음 길이 진행 + **1 MHz `gptimer` 알람 ISR(OOK)** 이 음정 반주기 `1,000,000 / (2 × hz)` µs 마다
  패드 출력 인에이블(OEN_SEL=1, `GPIO_ENABLE_REG[n]`)을 토글해 50% 구형파 OOK(AM) 변조를 만든다
  (예: 440 Hz → 1,136 µs, 880 Hz → 568 µs). 쉼표(`hz=0`)는 알람 정지·출력 OFF.
  음정은 AM 오디오 대역에 맞춰 **20~5000 Hz** 로 클램프된다(20000 Hz 요청 → 5000 Hz, 5 Hz 요청 → 20 Hz).
  애드온 종료 시 `rf_tone_cleanup()` 이 `gptimer` stop·disable·delete, `esp_timer` 정지·삭제,
  `ledc_stop()`·GPIO 입력 복원을 수행한다.
- 루트가 아니면 `nil, "root required: rf_tone"` 등. GPIO 22~25(ESP32-S3 에 없는 핀)는
  기존 `gpio_mode/read/write` 허용 목록에서도 제거됐다(허용: 11~14).

```lua
-- @name RF melody experiment (Root, experimental — not working well on hardware)
function main()
  if not mr.rf_play({ {660, 150}, {880, 150}, {0, 80}, {990, 250} }, 11, 200000) then
    mr.toast("RF FAILED")
  end
  mr.sleep(2000)
  mr.rf_stop()
end
```

### 8.2 실험 · 실기기 미검증: 외부 I²S 마이크 RX — `mr.mic_*` (2.2.13)

> **EXPERIMENTAL · 실기기 미검증 · Root 전용 · 기본 OFF.** INMP441 같은 디지털
> I²S 마이크 입력을 받는 **단독 RX** 채널이다(TX MAX98357A 와의 풀듀플렉스는
> 아직 지원하지 않는다 — TX 가 설정/열림 상태면 `mic_setup` 이 거부된다).
> 순정 ATS-Mini 에는 I²S 마이크가 없어 실제 하드웨어 검증은 하지 않았다(이론·호스트
> 테스트만).

| 함수 | 설명 |
|---|---|
| `mr.mic_setup(bclk, lrck, din[, rate])` | Root 전용. 세 핀은 서로 다른 **GPIO 11~14** 만 허용(예약·I²S TX·RF 반송파 충돌 거부). `rate` 8000~48000, 기본 16000. 성공 `true`, 실패 `nil, err` |
| `mr.mic_level()` | 현재 레벨을 `rms, peak` (각각 0~1000 정수)로 돌려준다. 32비트 슬롯(24비트 샘플)을 좌측 슬롯 모노로 읽어 RMS/피크를 계산. 설정 전·읽기 실패면 `nil, err` |
| `mr.mic_stop()` | I²S 채널 비활성·삭제 + 핀을 입력으로 복원. 애드온 종료·오류 시에도 자동 정리된다 |

```lua
-- @name I2S mic level (Root, hardware unverified)
function main()
  local ok, err = mr.mic_setup(11, 12, 13, 16000)
  if not ok then mr.toast("MIC: " .. tostring(err)); return end
  for i = 1, 20 do
    local rms, peak = mr.mic_level()
    mr.log("rms=" .. tostring(rms) .. " peak=" .. tostring(peak))
    mr.sleep(100)
  end
  mr.mic_stop()
end
```

**2.2.5 `audio_stream` 수정 메모:** 예전 스트림 태스크는 9,216 B 짜리 `int32`
임시 버퍼를 8 KiB 스택 위에 잡아 두어 스택 오버플로가 났고, 스테레오에서
`int32` 단어를 `int16` 처럼 읽어 소리가 깨졌다. 이제 임시 버퍼 없이 `pcm[]`
안에서 제자리로 볼륨을 곱하고(모노는 뒤에서부터 스테레오로 복제), 스택을
쓰지 않는다. `mr.i2s_setup()` 은 2.2.5 부터 Root 전용이다. 외부 I²S DAC
실기 검증은 아직 하지 않았으니(이론·호스트 테스트만) 먼저 작은 볼륨으로
시험할 것.

---

## 9. GPIO · I²C (Root 전용)

```lua
-- @name SHT sensor probe

function main()
  mr.gpio_mode(13, "in")
  mr.gpio_mode(14, "out")
  mr.gpio_write(14, 1)
  local ok = mr.i2c_write(0x44, {0x24, 0x00})
  mr.sleep(20)
  local raw = mr.i2c_read(0x44, 6)
  mr.toast("read " .. #raw .. " bytes")
end
```

| 함수 | 설명 |
|---|---|
| `mr.gpio_mode(pin, mode)` | `"out"`, `"in"`, `"pullup"` |
| `mr.gpio_read(pin)` | 0 또는 1 |
| `mr.gpio_write(pin, v)` | `true`/`false`, `1`/`0` |
| `mr.i2c_write(addr, {b1, b2, ...})` | 1~32 바이트 → bool |
| `mr.i2c_read(addr, len)` | 1~32 바이트 문자열, 실패하면 `nil, "i2c read failed"` |

쓸 수 있는 핀은 **11, 12, 13, 14, 22, 23, 24, 25** 뿐이다. 보드가 쓰는 핀은
`nil, "<pin> is reserved on this board"` 로 거부한다. I²C 주소는 `0x08`~`0x77`
이고 `0x11`(SI4732) 은 막는다.

### 9.1 `mr.adc_sample(pin[, count, rate_hz])` — Root 전용, EXPERIMENTAL / UNVERIFIED (이론·호스트 테스트만)

> **EXPERIMENTAL / UNVERIFIED on hardware (theory test only).** 2.2.2 에서
> API·인자 검증·호스트 테스트만 마쳤고 실제 기기에서의 타이밍·정확도는 아직
> 확인하지 않았다. CW 샘플링 감지용 실험으로만 써 본다.

- `pin`: ADC2 핀 **11..14** 만 허용 (ESP32-S3 `GPIO11 = ADC2_CH0` … `GPIO14 = ADC2_CH3`).
- `count`: 기본 256, **16..1024** 로 자름. `rate_hz`: 기본 8000, **100..20000** 로 자름.
  전체 캡처는 약 1초 이하가 되도록 `count <= rate_hz` 로 한 번 더 제한한다.
- **Wi-Fi 가 켜져 있으면(`s_wifi_mode != 0`) 거부**: `nil, "wifi active (ADC2 conflict)"`.
  ADC2 는 Wi-Fi 하드웨어와 공유하므로 Wi-Fi 를 끄거나 `-- @wifi` 를 쓰지 않는
  애드온에서만 시도한다. 핀 허용 밖이면 `nil, "pin not ADC2 (11..14)"`.
- 성공: `{ pin=, count=, rate_hz=, samples={ raw, ... } }` — 12비트 원시값(0..4095).
  버퍼는 PSRAM 에 최대 2 KiB(1024×2B)만 잡고 끝나면 해제한다. 루프 중 종료
  요청이 오면 `E_EXIT` 로 빠진다. 샘플 사이는 64개마다 `taskYIELD()` 로 메인
  루프에 양보한다.
- 실패: `nil, "adc busy"`, `nil, "adc config failed"`, `nil, "adc read failed"`, `nil, "no memory"`.

---

## 10. 언어팩 (`/flash/lang`)

언어팩은 데이터 전용 Lua 파일이다. 화면 문자열 키를 그 언어 글로 바꿔 준다.

```lua
-- @lang ko
-- @name 한국어
-- @flag KR
return {
  ["Radio"] = "라디오",
  ["Settings"] = "설정",
}
```

- **내장 언어 5개국**: `en` · `ko` · `ru` · `de` · `pt` (English / 한국어 /
  Русский / Deutsch / Português). 컴파일 내장이라 `/flash/lang` 에 파일이 없어도
  항상 동작하고, 5×2 국기 화면의 첫 줄을 채운다. `/flash/lang/*.lua` 를
  추가하면 같은 화면의 나머지 칸에 함께 나온다. 키가 없는 항목은 영어로 떨어진다.
- 팩 한도: 문자열 **256개**, 키 **64바이트**, 값 **96바이트** 까지 저장한다
  (`MAX_STR 256`, `KEY_LEN 64`, `VAL_LEN 96`). 문자열 표는 PSRAM 에 둔다.
- 국기 코드: `KR GB US JP CN DE FR IT ES RU PT BR`. 이 밖의 코드는 회색 대체
  아이콘으로 보인다.
- 파일 관리자에서 `.lua` 를 고르고 **Language pack** 을 누르면 헤더의
  `-- @lang <코드>` (없으면 파일 이름)를 코드로 `/flash/lang/<코드>.lua` 에
  설치한다. 같은 코드가 있으면 덮어쓴다. 내장 5개 코드는 설치 대상에서 제외한다.
- 글자: 라틴-1 유럽어(`U+00A0..U+00FF`, `ä ö ü ß ç ã é …`), 키릴(러시아어),
  한글 16×16 비트맵(NanumGothic 기반, OFL)을 그린다. 일본어 가나·한자는 내장
  글꼴이 없다.
- 언어팩 작성·설치 방법은 **[`example-lang-packs/GUIDE.ko.md`](../../example-lang-packs/GUIDE.ko.md)**
  (English: [`GUIDE.md`](../../example-lang-packs/GUIDE.md)), 전체 키 템플릿은
  [`example-lang-packs/ko.lua`](../../example-lang-packs/ko.lua) 에 있다.
- 부팅 스플래시의 진행 문구는 `boot.loading` 키를 탄다. 영어 기본값은
  `Loading...`, `ko` 팩에서는 `불러오는 중...` 이다. 언어 설정이 없거나 팩을
  읽기 전(부트 극초반)에는 영어 기본값 `Loading...` 을 그대로 쓴다.

---

## 11. 웹 파일 API (`/api/files`)

STA/AP 로 접속한 웹 UI 에서 `/flash` 를 그대로 다룬다. 애드온이 `/flash` 에
쓸 수 없으므로 파일을 올리고 고치는 일은 이 API 로 한다.

| 요청 | 하는 일 |
|---|---|
| `GET /api/files?path=/flash/addons` | 폴더 목록 JSON (`name`, `dir`, `size`) |
| `POST /api/files/upload?path=/flash/addons/x.lua` | 본문을 파일로 저장 (스트리밍, 최대 256 KiB) |
| `GET /api/files/download?path=/flash/decode/x.txt` | 파일 내려받기 |
| `DELETE /api/files?path=/flash/addons/x.lua` | 파일/폴더 삭제 |
| `POST /api/files/mkdir?path=/flash/newdir` | 폴더 만들기 |
| `POST /api/files/copy?src=/flash/a.txt&dst=/flash/sub` | 폴더로 복사 |
| `POST /api/files/move?src=/flash/a.txt&dst=/flash/sub` | 폴더로 이동/이름 변경 |
| `GET /api/addons` | `/flash/addons` 의 `.lua` 목록 (`file`, `name`, `trusted`) |
| `POST /api/addons/upload?name=x.lua` | 애드온 업로드 (최대 512 KiB) |
| `POST /api/addons/run?file=x.lua` | 실행 (메인 루프에 요청만 넣고 바로 응답) |
| `POST /api/addons/delete?file=x.lua` | 삭제 |

- `/files` 페이지에 업로드·목록·내려받기·삭제 UI 가 있다.
- `/flash/web/index.html` 이 있으면 `/` 가 기본 페이지 대신 그 파일을 서빙하고,
  `/flash/web/` 의 정적 파일은 `/web/<이름>` 으로 열린다. 즉 웹 UI 자체를
  LittleFS 로 바꿔 끼울 수 있다.
- 예전 펌웨어가 남긴 `wifi.txt` 는 목록에도 내려받기에도 나오지 않는다.
  Wi-Fi 저장 목록은 지금은 NVS 에만 있다.

---

## 12. 참고

- 애드온 태스크는 우선순위가 UI 메인 루프와 같고, 한 번에 하나만 돈다.
  화면 그리기는 메인 루프가 대신 처리하므로 그리는 중에도 입력이 밀리지 않는다.
- 실행 중에는 BLE·Wi-Fi·음원 스트림을 멈춘다(`-- @wifi` 예외).
- 실행을 시작할 때 Wi-Fi/BLE 를 내린 뒤 50 ms 쉬고, 이전 애드온 태스크의 스택이
  회수되길 최대 400 ms 기다린 뒤(내부 RAM 가장 큰 블록 16 KiB 목표) Lua 태스크를
  띄운다. 태스크 스택은 내부 RAM 16 KiB(실패 시 12 KiB → 10 KiB)라, 독점 모드
  진입으로 내부 RAM 이 회수된 뒤에 잡힌다.
- 스크립트는 `addons_run_path()` 가 한 번만 읽어 CRC·`-- @wifi` 검사에 쓰고
  그 버퍼를 그대로 태스크에 넘긴다(태스크가 플래시를 다시 읽지 않는다).
- 끝나거나 길게 눌러 나가면 Lua 상태·태스크 스택·스크립트 버퍼를 모두
  해제하고 메인 라디오 화면으로 돌아간다.
- 오류로 끝나면 시리얼 로그(`addon: <파일>: ...`)에 남는다. 문법 오류는
  `E_SYNTAX: ...`, 실행 오류는 `E_RUNTIME: ...` 로 표시된다.
- **오류 화면 (`HMI_ERROR`, 2.2.10 테마 리디자인):** 애드온이 오류로 끝나면
  0.6초 토스트 대신 **비치명 전체 화면 오류 화면**이 뜬다. 4테마 색
  (`UI_BG`/`UI_PANEL`/`UI_LINE`/`UI_ACC`/`UI_FG`/`UI_MUTED`)을 그대로 따르는
  차분한 카드 디자인에 원형 `!` 아이콘, 정중한 두 줄 안내
  ("애드온 실행 중 문제가 발생하여 / 잠시 중단했습니다."), 그리고 Lua 오류를
  `위치`(예: `addons/yuri_meteor3.lua (line 97)`)·`코드`(`E_RUNTIME`)·`내용`
  세 줄로 나눠 보여 준다. 하단 안내는 10px 작은 글씨다. **라디오 소리는 계속
  나오고**, 자동으로 사라지지 않으며, 새 버튼 입력으로만 닫혀 라디오 화면으로
  돌아간다. 부팅 시 패닉/WDT 을 알리는 기존 크래시 보고 화면은 그대로다.
- 애드온이 오류로 끝나도 `mr.store_set()` 으로 바꾼 저장소는 `mr_lua_close()`
  에서 그대로 플래시에 기록된다.
- 애드온이 도는 동안 `mr.set_freq()`·`set_band()`·`set_mode()`·`set_vol()` 같은
  잦은 조작은 자동 저장(`mark_change()` → 0.8초/15초 NVS 저장)을 켜지 않는다
  (플래시 수명 보호, 상단바 `SAVE` 칩이 애드온 화면을 덮지 않음). **명시적 저장**
  `mr.save_settings()` 와 `mr.preset_save()` 만 예외로 저장된다. 자동 저장은
  애드온이 끝난 뒤로 미뤄진다.
- 상단바 알림 슬롯과 `SAVE` 칩은 애드온이 화면을 소유한 동안 그리지 않는다.

---

## 13. 앱 화면 메모 (2.2.5) — Weather · Where? · Quick

- **Weather 6페이지 (2.2.10, 4테마 자동 연동)** — 회전으로 페이지 이동:
  `NOW`(하늘 띠 y=18..80 60fps 애니메이션 + 도시·현재 기온·최고/최저·체감 +
  `HOURLY` 8칸 + `FINE DUST`/`WIND`/`HUMIDITY` 타일), `7-DAY`(파랑→주황 온도 범위
  그라디언트 바), `DETAILS`(2×3 전문 지표 카드), `SUN & SPACE`(일출~일몰 궤적 아크 +
  Kp·F10.7·NOAA R/S/G·태양풍 Bt/Bz), `HF BANDS NOW`(MUF/LUF + 160m~10m 5칸 신호 바 +
  한 줄 총평), `LOCATIONS`(아래, `y=35` 시작으로 상단 겹침 수정). 대기질
  `PM2.5`/`PM10`/`US AQI` 는 Open-Meteo **모델 추정치**다.
- **웹 UI 날씨 위치 설정 (2.2.10):** `System → Settings` 의 `WEATHER LOCATION`
  카드에서 AUTO(IP) 전환, 도시/좌표 직접 입력, 저장 목록(`wxlist`, 최대 10개)의
  선택·추가·삭제를 할 수 있다(`GET/POST /api/wxloc`). 라디오 쪽 설정과 같은
  목록을 쓴다.
- **숨은 메뉴 (2.2.10):** `About` 화면에서 짧게 7번 누르면 진단(PSRAM/DRAM·업타임·
  리셋 사유·명령 드롭·칩 온도)·60fps 스플래시 다시 보기·오류 화면 미리 보기·FPS
  오버레이·날씨 별똥별 1개 즉시 쏘기의 안전한 5개 항목이 열린다(eFuse/초기화 없음).
- **위치:** `weather_location`(NVS `wxloc`)은 그대로 호환된다. 값이 비어 있거나
  `AUTO` 면 **배경 태스크**가 키 없는 IP 지오로케일(`https://ipwho.is/`, 실패 시
  `https://get.geojs.io/v1/ip/geo.json`)로 국가·도시·좌표를 찾고, 오프라인이거나
  실패하면 중립 기본값 `SEOUL` / `Korea` 로 떨어진다. 부팅을 막지 않으며, 결과는
  `/flash/wxgeo.txt` 에 캐시한다. 기존 사용자가 저장해 둔 `weather_location` 은
  자동으로 덮어쓰지 않는다. 도시 이름을 넣으면 Open-Meteo 지오코딩이 국가도
  함께 읽는다(`weather_country()`, `weather_place()` = `"Korea, Busan"` 형식).
- **LOCATIONS 페이지 (5/6):** 회전=행 이동, 누르기=선택, 길게=`Current Location (IP)`/
  `+ Add City` 에서는 뒤로, 저장된 위치에서는 삭제. `Current Location (IP)` 는
  `AUTO` 로 두고 즉시 IP 재감지, `+ Add City` 는 키패드로 도시 이름 또는
  `lat,lon` 입력. 저장된 위치는 최대 **10개**이고 새 NVS 키 `wxlist` 에 들어간다.
  선택하면 Weather·`Where?`·`mr.get_location()` 이 즉시 그 위치로 바뀐다.
- **`Where?`** — 지도가 전폭 `308×104`, 아래 2줄 정보 바: 방송국 이름 + km/BRG,
  `RX Country, City  >  TX Country, Place`(+자리가 되면 SFI/Kp). 국가 이름은
  RODATA ITU 표(`ui_where_itu.h`)를 쓰고, 모르는 코드는 `<ITU> <site>` 로 떨어진다.
- **Quick 메뉴**: 12번째 항목 `Seek`(비트 11 = `0x0800`) 추가. 메뉴의 SEEK 와
  같은 동작을 실행한다. 기존에 11개 전부 켬(`0x07FF`)으로 저장된 설정은 12개 전부
  켬(`0x0FFF`)으로 자동 이전되고, 사용자가 일부만 켜 둔 마스크는 그대로 남는다.
