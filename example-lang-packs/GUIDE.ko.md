# FoxClover 언어팩 가이드 (v2.2.2)

한국어 · [English](GUIDE.md)

FoxClover 2.2.2 는 **내장 언어 5개국** — English(`en`), 한국어(`ko`),
Русский(`ru`), Deutsch(`de`), Português(`pt`) — 을 품고 있고,
**`/flash/lang/<코드>.lua`** 에 데이터 전용 Lua 팩을 넣어 더 추가할 수 있습니다.
이 폴더에는 전체 키 템플릿([`ko.lua`](ko.lua))과 규칙이 있습니다.

## 1. 팩 형식

언어팩은 테이블 하나를 돌려주는 평범한 Lua 파일입니다. 키는 펌웨어가 쓰는
영어 원문, 값은 번역문입니다.

```lua
-- @lang xx
-- @name My Language
-- @flag US
return {
  ["Settings"] = "My Settings",
  ["Radio"] = "My Radio",
}
```

| 헤더 | 뜻 |
|---|---|
| `-- @lang xx` | NVS 에 저장되는 언어 코드이자 `/flash/lang/xx.lua` 파일 이름 (영문/숫자/`_`/`-`, 7자 이하, 소문자로 정규화). 없으면 파일 이름을 씁니다. |
| `-- @name My Language` | Settings ▸ System ▸ Language 화면에서 국기 아래에 보이는 이름. |
| `-- @flag XX` | 5×2 국기 선택 화면에 보일 24×16 국기 코드. |

- 키가 없거나 팩을 못 읽으면 **영어**로 떨어집니다.
- 내장 코드 `en`, `ko`, `ru`, `de`, `pt` 는 같은 코드의 팩으로 덮어쓸 수 없습니다
  (Files ▸ Language pack 설치가 거부합니다).
- `-- @lang xx` 는 파일 맨 위 주석 블록에서만 읽습니다. Lua 문법 오류나 빈
  테이블이면 `Language pack failed` 토스트와 함께 영어로 폴백합니다.

## 2. 설치 방법

1. `xx.lua` 를 `/flash` 에 올립니다 (웹 UI **Files** 탭, `/api/files/upload`,
   USB-Serial 콘솔 `mrput`).
2. 기기에서 **Settings ▸ Files**(또는 Files 타일)를 열고 `xx.lua` 를 골라
   **Language pack** 을 누릅니다. `/flash/lang/<코드>.lua` 로 복사됩니다.
3. **Settings ▸ System ▸ Language** 를 엽니다. 5×2 국기 화면의 첫 줄에는 내장
   5개국이, 둘째 줄에는 `/flash/lang` 의 팩이 최대 5개까지 나옵니다. 고르면
   바로 적용되고 NVS 에 저장됩니다.

`/flash/lang/<코드>.lua` 에 직접 넣어도 됩니다. Language 화면을 열 때마다
폴더를 다시 검색합니다.

## 3. 한도

| 항목 | 한도 |
|---|---|
| 팩당 문자열 수 (`MAX_STR`) | 256 |
| 키 길이 (`KEY_LEN`) | 64바이트 (종료 NUL 포함이므로 실제 최대 63바이트) |
| 값 길이 (`VAL_LEN`) | 96바이트 (종료 NUL 포함이므로 실제 최대 95바이트) |

- 키와 값은 UTF-8 입니다. 같은 키가 두 번 나오면 첫 값만 씁니다.
- 문자열 표는 PSRAM 에 잡습니다(내부 RAM 사용 0).
- 63/95바이트를 넘는 키·값은 `snprintf` 로 조용히 잘립니다 — 짧게 유지하세요.
- 이 폴더의 `ko.lua` 는 FoxClover v2.2.3 의 모든 키 215개를 담고 있습니다.
  번역 시작용으로 복사하고, 펌웨어가 업데이트되면 `lang.c` 내장 표와 비교해
  새 키·바뀐 키를 맞추세요.

## 4. 국기 코드

지원 24×16 픽셀아트 국기 (`ui_flags.h`):

`KR` `GB` `US` `JP` `CN` `DE` `FR` `IT` `ES` `RU` `PT` `BR`

모르는 코드는 회색 대체 아이콘(십자)으로 보입니다(팩은 정상 동작).

## 5. 글자 집합과 글꼴

펌웨어는 4bpp 안티앨리어싱 라틴 글꼴과 고정 셀 넓은 글자 표를 씁니다.

| 문자 | 지원 범위 | 참고 |
|---|---|---|
| ASCII + **라틴-1** (`U+00A0..U+00FF`) | 전체 | 독일어 `ä ö ü ß`, 포르투갈어 `ã ç é ê í ó õ ú`, 프랑스어·스페인어·이탈리아어 등 추가 폰트 데이터 없이 그대로 나옵니다. |
| 키릴 (`U+0410..U+044F` 등) | 내장 `cyrfont16` | 러시아어 가능. 넓은 글자는 정사각형 고정폭이라 긴 문장이 라틴보다 넓어 보일 수 있습니다. |
| 한글 (`U+AC00..U+D7A3`) | 내장 16×16 `krfont` (NanumGothic, OFL) | 1비트 비트맵이라 AA 라틴 글씨보다 가늘고 각집니다. |
| 일본어 가나·한자, 중국어 한자 | **없음** | 빈 네모(□)로 나옵니다. 로마자 표기나 다른 언어를 쓰세요. |

라틴-1 밖의 유럽 문자(그리스 문자, 폴란드어 `ł`, 튀르키예어 `ğ`=`U+011F` 등)는
AA 글꼴에 없어 빈 네모로 나옵니다.

## 6. 확인 목록

- Language 화면 둘째 줄에 새 국기와 이름이 보이는지 (외부 팩 최대 5개).
- 고르면 즉시 적용되고 상단바·Settings·About 의 번역된 문자열이 바뀌는지,
  키가 없는 항목은 영어로 보이는지.
- 가장 긴 번역이 메뉴를 넘지 않는지 (`fit_text()` 가 `..` 로 자르므로 깨지진
  않지만, 짧은 라벨이 보기 좋습니다).
- 새 팩을 올린 뒤 Language 화면을 다시 열면 재검색됩니다.
- 시리얼 로그: 성공 시 `language <코드> (N strings)`,
  실패 시 `language pack <코드> missing/invalid -> en`.

## 참고

- API·애드온 문서: [`v2/docs/lua-api.md`](../v2/docs/lua-api.md) (English: [`v2/docs/lua-api.en.md`](../v2/docs/lua-api.en.md))
- 내장 표 소스: `v2/main/lang.c` (`KR[]`, `RU[]`, `DE[]`, `PT[]`)
- 내장 팩 이름·국기: `v2/main/lang.c` 의 `scan_packs()`
- 국기 렌더러: `v2/main/ui/ui_flags.h`, `v2/main/ui/ui_lang.c`
