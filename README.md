# FoxClover

**FoxClover 2.0.1** — ATS-Mini (ESP32-S3 N16R8 + SI4732) 포켓 라디오 펌웨어.

수신, 편의, 디자인, 매일 쓰는 재미. 포켓 라디오가 잘해야 할 것에 집중합니다.

## 방향

처음에는 모든 디지털 모드를 한 펌웨어에 넣는 all-in-one 디코더를 만들려고
했습니다. 직접 해 보니 한계와 거친 부분이 분명했고, 반쯤 동작하는 디코더를
얹어 두기보다 손을 떼는 쪽을 택했습니다. 지금은 **수신, 조작 편의, 화면
디자인, 일상적인 사용성**에 집중합니다. 예전 디코더 라인(miniradio 1.2.33)은
`miniradio-last` 브랜치에 그대로 보존해 두었습니다.

## FoxClover 2.0.1 수정 사항 (2.0.0 이후)

- **한국어 · 러시아어 글자 안 보이던 버그 수정** — `aa_draw_cell()` 의 안티앨리어싱
  알파가 항상 0 으로 계산돼 한글 · 키릴 글자가 배경색으로만 그려지던 문제를
  고쳤습니다 (`(acc * 15 + 32768) >> 16`, 0..15).
- **AFC 알약 실시간 갱신** — `rsq_poll()` 에서 `ui_dx_afc_poll()` 을 불러 신호
  주기 갱신 때마다 초록(락) ↔ 앰버(레일) 점이 바뀝니다.
- **2×2 시각 테마 선택기** — 설정 > Display > Theme 을 누르면 4개 테마가 각자
  자기 색으로 그린 카드(워드마크 · 미니 AFC 알약 · 이름 · 색 4칸)로 2×2
  배열되어 보입니다. 돌리면 이동, 누르면 바로 적용 + 짧은 토스트, 길게
  누르면 Display 로 복귀.
- **Quick items 편집기** — 켬/끔 스위치만 남기고 `ON`/`OFF` 글자를 뺐습니다.
- **부팅 스플래시 → 메인** — 라디오 초기화 · 첫 배터리 · 첫 RSQ(최대 120 ms) ·
  EiBi 방송국 조회 · 진행 바 100% 가 끝난 뒤에만 넘어가고, 120 ms 페이드아웃 →
  어두운 상태에서 완성 프레임 한 번에 전송 → 8 ms 대기 → 240 ms ease-out
  페이드인으로 이어집니다.
- **전환 끊김 원인 수정(프레임 수 줄임 없음)** — 메뉴 → 메인 · 메뉴 열기/닫기
  애니메이션이 매 프레임 화면 전체를 두 번 다시 그리던 것을, 전환 시작 때
  PSRAM 스냅샷 두 장을 한 번만 찍고 프레임마다 가로 조각만 `memcpy` + 1회
  전송으로 바꿨습니다 (11프레임 유지).
- **EiBi** — `9580 kHz` 05:51 UTC 화요일(KBS World Radio) 실황 회귀 테스트 추가.
  구버전 DB 가 남아 있으면 `Where?` 와 메인 방송국 줄에 `OLD DB - DOWNLOAD AGAIN`
  안내를 띄웁니다 (`No station match` / 빈 줄 대신).

## FoxClover 2.0.0 주요 내용

- **4가지 다크 테마** — `Clover`(기본: `#0C141F` 바탕 · `#152130` 카드 ·
  `#E4ECF5` 글자 · `#66C973` 초록 + `#BAACF0` 라벤더), `Lavender`, `Blue`,
  `Amber`. 설정 > Display > Theme의 2×2 카드 선택기에서 바꿉니다.
  - 스플래시 워드마크도 테마를 따라갑니다. `Clover` → **Clover**(초록),
    `Lavender` → **Fox**(라벤더), `Blue` / `Amber` → 두 가지 색 **FoxClover**.
  - 스플래시는 워드마크 + 4 px ease-out 진행 바 + 맨 아래 빌드 번호만
    표시합니다.
- **밴드별 · 모드별 기억** — 밴드마다 마지막 주파수 · 모드 · 스텝을,
  모드(FM / AM / LSB / USB)마다 대역폭 · AGC · RF gain · SoftMute · AVC ·
  Squelch · BFO · Hi-Cut을 기억합니다.
- **Extras** —
  - `Clock`
  - `Weather` — Open-Meteo 현재 · 시간별 · 3일 예보, PM10 / PM2.5,
    마지막 응답 캐시
  - `Where?` — 오프라인 세계 지도 윤곽, 주야 회색선(grey line), EiBi
    송신소까지의 대권 호 · 거리 · 방위, NOAA SFI / Kp
- **EiBi v3** — ITU 국가 코드와 송신소 코드를 저장하는 v3 데이터베이스.
  같은 채널의 다른 방송을 5초마다 `1/N`으로 회전 표시하고, 다운로드 실패는
  `NO NET` · `LOW MEM` · `TASK ERR` · `FS ERR` · `HTTP xxx` · `TIMEOUT` ·
  `WRITE ERR` · `PARSE 0` · `RENAME ERR` 사유 코드로 보여 줍니다.
- **QUICK** — 길게 눌러 여는 세로 퀵 리스트에 `Hi-Cut`을 넣었고,
  설정 > Display > Quick items의 스위치로 표시 항목을 켜고 끕니다(마지막
  한 항목은 끌 수 없음).
- **언어** — English / 한국어 / Русский 내장, `/flash/lang/*.lua` 언어팩
  추가 로드, 빠진 키는 English 폴백.
- **Lua 5.4.7 애드온** — `-- @name` 헤더를 가진 실행형 애드온. 힙은 PSRAM
  전용(상한 512 KiB, 내부 RAM 폴백 없음), 유휴 메모리 0, 8M 명령 예산과
  `pcall` 오류 격리로 실패해도 재부팅 없이 사유를 보여 주고 라디오로
  돌아옵니다. 애드온이 화면을 쓰는 동안 BLE · Wi-Fi를 잠시 내렸다가
  끝나면 이전 상태로 되돌립니다.
- **화면** — 320x170 패널, 상단바 고정 슬롯 + 알림 큐(`SAVE` 등), 3x2 설정
  그리드, Pro / RF 전용 화면, 4bpp 안티앨리어싱 글꼴, 24x24 아이콘,
  `/flash` 파일 관리자, `.layout` 런타임 레이아웃.
- **그 밖에** — CPU 80 / 160 / 240 MHz(기본 160), ATS 최대 99국, 6단계 첫
  부팅 마법사, Wi-Fi 스캔 · 저장된 SSID 자동 연결, 배터리 표시,
  About(GitHub QR · 라이선스 · 실시간 Status).
- **아직** — Web UI 개편은 진행 중이라 아직 들어가지 않았습니다. 내장 OTA는
  없습니다.

## 저장소 구성

- `v2/` — **FoxClover 2.0.1** ESP-IDF 프로젝트(빌드 대상)
- 루트의 `main/` · `components/` · `docs/` · `nuttx/` — 예전 miniradio 1.x
  소스 라인
- 브랜치
  - `main` — FoxClover 2.0.1
  - `miniradio-last` — 이전 `main`(miniradio 1.2.33, 디코더 라인) 보존
  - `v2-renewal` — 개발 브랜치

## Build

ESP-IDF v5.5.2, target `esp32s3` 기준입니다.

```sh
cd v2
idf.py build
idf.py merge-bin
```

- 빌드 번호는 앱 디스크립터의 빌드 시각(`YYMMDDHHMMSS`)이라 증분 빌드에서는
  캐시됩니다. 새로 찍으려면
  `build/esp-idf/esp_app_format/CMakeFiles/__idf_esp_app_format.dir/esp_app_desc.c.obj`
  를 지우고 빌드하세요.
- 산출물은 `v2/prebuilt/`에 복사해 둡니다. 크기 · SHA-256 · 플래시 주소는
  [v2/prebuilt/README.md](v2/prebuilt/README.md)에 있습니다.
- eFuse, Secure Boot, Flash Encryption 옵션은 사용하지 않습니다.

## Flashing

원클릭(부트로더 + 파티션 테이블 + OTA 데이터 + 앱):

```sh
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x0 miniradio-v2-merged.bin
```

앱 영역만(App0 `0x10000`):

```sh
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x10000 miniradio-v2.bin
```

16 MB 플래시(QIO, 80 MHz) 기준입니다. `0x0`에 쓰기 전에는 16 MB 전체
백업을 권합니다. 바이너리 파일명은 기존 이름(`miniradio-v2*.bin`)을
유지합니다.

## License

프로젝트 코드는 MIT License입니다. 자세한 내용은 [LICENSE](LICENSE)를
참고하세요. 서드파티 고지는 [licenses](licenses)와 각 컴포넌트의 라이선스
파일을 따릅니다.

---

### English summary

**FoxClover 2.0.1** is the ATS-Mini (ESP32-S3 N16R8 + SI4732) firmware in
`v2/`. Earlier attempts at all-in-one digital text decoders hit hard limits and
rough edges, so they were dropped instead of shipping half-working; the
firmware now focuses on reception, convenience, design and everyday
usability. The legacy decoder line is preserved on the `miniradio-last`
branch. Highlights: four dark themes (Clover, Lavender, Blue, Amber) with a
theme-reactive splash wordmark, per-band and per-mode memory, Extras (Clock,
Weather, Where? with great-circle arc, grey line and SFI/Kp), EiBi v3 with
5 s station rotation and explicit failure reasons, QUICK with Hi-Cut and an
ON/OFF editor, built-in EN / KO / RU plus `.lua` language packs, and Lua
5.4.7 add-ons with error isolation and BLE/Wi-Fi restore. The Web UI overhaul
is still in progress. Binary names stay `miniradio-v2*.bin`. MIT licensed.
