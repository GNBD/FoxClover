/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Language packs.
 *
 *   /flash/lang/en.lua, /flash/lang/ko.lua, ...   (one Lua table each)
 *
 * Every pack is data only: the file returns a table
 *
 *   -- @name 한국어
 *   -- @flag KR
 *   return { ["Radio"] = "라디오", ... }
 *
 * English is the built-in identity pack (the source strings); Korean, Russian,
 * German and Portuguese are compiled in as well (FoxClover 2.2.2: EN·KO·RU·DE·PT)
 * so the device is usable with an empty filesystem; any extra .lua file in
 * /flash/lang is listed next to them after a rescan.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#include "freertos/FreeRTOS.h"
#include "esp_log.h"
#include "nvs.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

#include "esp_heap_caps.h"
#include "flashfs.h"
#include "lang.h"

static const char *TAG = "lang";

#define MAX_STR 256
#define KEY_LEN 64
#define VAL_LEN 96

typedef struct {
    char key[KEY_LEN];
    char val[VAL_LEN];
} lang_str_t;

typedef struct {
    char code[8];
    char name[24];
    char flag[4];
    bool builtin;
} lang_info_t;

/* 2.2.2: string table lives in PSRAM (40 KB with MAX_STR 256 / KEY_LEN 64 /
   VAL_LEN 96). Internal RAM fallback only if PSRAM cannot be allocated.
   s_str is touched only from the UI/main task and language-pack loader (never
   from an ISR or a flash-cache-disabled path). */
static lang_str_t *s_str;
static int s_str_n;
static char s_code[8] = "en";

static lang_info_t s_list[12];
static int s_list_n;

/* ---------------------------------------------------------------- 한국어 */

typedef struct {
    const char *k;
    const char *v;
} kv_t;

static const kv_t KR[] = {
    {"Settings", "설정"}, {"Pro / RF", "전문 설정"},
    {"Pro/RF", "전문/RF"}, {"Pro / RF tuning", "전문 수신 설정"},
    {"Automatic gain (AUTO default)", "자동 이득 (기본 AUTO)"}, {"FM 0-31 dB / AM depth", "FM 0~31 dB / AM 감쇠"},
    {"FM 50us / 75us", "FM 50us / 75us"}, {"Forecast for your place", "내 위치 날씨 예보"},
    {"Language pack failed", "언어팩 실패"}, {"Language pack", "언어팩"},
    {"Radio", "라디오"}, {"Tune", "튜닝"},
    {"Audio", "오디오"}, {"Display", "화면"},
    {"Network", "네트워크"}, {"Bluetooth", "블루투스"},
    {"BT", "블루투스"}, {"Presets", "프리셋"},
    {"Tools", "도구"}, {"System", "시스템"},
    {"Decode", "디코드"}, {"Clock", "시계"},
    {"Weather", "날씨"}, {"Files", "파일"},
    {"Add-ons", "애드온"}, {"Language", "언어"},
    {"Band", "밴드"}, {"Receive band", "수신 대역"},
    {"Mode", "모드"}, {"AM / FM / LSB / USB", "AM / FM / LSB / USB"},
    {"Step", "스텝"}, {"Tuning step", "튜닝 간격"},
    {"Bandwidth", "대역폭"}, {"IF filter", "IF 필터"},
    {"BFO", "BFO"}, {"SSB offset", "SSB 오프셋"},
    {"AGC", "AGC"}, {"Automatic gain", "자동 이득"},
    {"Seek", "시크"}, {"Search next station", "다음 방송 찾기"},
    {"Scan", "스캔"}, {"Spectrum scan of the band", "대역 스펙트럼 스캔"},
    {"ATS", "ATS"}, {"Auto store FM stations", "FM 방송 자동 저장"},
    {"ATS list", "ATS 목록"}, {"Found stations", "찾은 방송"},
    {"Volume", "볼륨"}, {"Speaker level", "스피커 크기"},
    {"AVC", "AVC"}, {"AM/SSB max gain", "AM/SSB 최대 이득"},
    {"Soft mute", "소프트 뮤트"}, {"AM/SSB mute depth", "AM/SSB 감쇠"},
    {"Line filter", "라인 필터"}, {"AM audio filter", "AM 오디오 필터"},
    {"Squelch", "스켈치"}, {"RSSI / SNR mute", "RSSI / SNR 음소거"},
    {"Brightness", "밝기"}, {"Backlight level", "백라이트 밝기"},
    {"Auto brightness", "자동 밝기"}, {"Follow local time", "현지 시간 기준"},
    {"Theme", "테마"}, {"Colour palette", "색 팔레트"},
    {"Animations", "애니메이션"}, {"Menu motion", "메뉴 전환 효과"},
    {"Screen off", "화면 끄기"}, {"Idle display timeout", "대기 화면 시간"},
    {"Bottom bar", "하단 표시"}, {"Signal panel mode", "신호 패널 방식"},
    {"Signal rate", "신호 갱신"}, {"RSQ refresh", "RSQ 주기"},
    {"Wi-Fi", "Wi-Fi"}, {"Access point / station", "AP / 스테이션"},
    {"Bluetooth link", "블루투스 연결"}, {"Paired reset", "페어링 초기화"},
    {"Forget paired devices", "기기 삭제"}, {"Store station", "방송 저장"},
    {"Save current frequency", "현재 주파수 저장"}, {"Favorites", "즐겨찾기"},
    {"Saved presets", "저장한 프리셋"}, {"EiBi", "EiBi"},
    {"Shortwave schedule", "단파 방송 시간표"}, {"Splash", "스플래시"},
    {"Startup screen", "시작 화면"}, {"About", "정보"},
    {"Version and build", "버전과 빌드"}, {"Battery", "배터리"},
    {"Status battery view", "배터리 표시"}, {"CPU", "CPU"},
    {"Core clock", "코어 클럭"}, {"Time", "시간"},
    {"Set clock", "시계 설정"}, {"UTC offset", "UTC 오프셋"},
    {"Local time zone", "현지 시간대"}, {"Unit", "단위"},
    {"MHz / kHz", "MHz / kHz"}, {"Power save", "절전"},
    {"Lower clock and light", "클럭과 밝기 낮추기"}, {"Decoder", "디코더"},
    {"CW / RTTY / SSTV", "CW / RTTY / SSTV"}, {"Decode Settings", "디코드 설정"},
    {"Input, save and Wi-Fi", "입력·저장·Wi-Fi"}, {"Back", "뒤로"},
    {"Go to Radio", "라디오로"}, {"RDS", "RDS"},
    {"Radio text data", "라디오 텍스트"}, {"Hi-Cut", "하이컷"},
    {"FM high cut", "FM 고음 컷"}, {"Large clock display", "큰 시계 화면"},
    {"Browse /flash", "/flash 둘러보기"}, {"New folder", "새 폴더"},
    {"Rename", "이름 변경"}, {"Delete", "삭제"},
    {"Run", "실행"}, {"Open", "열기"},
    {"Name", "이름"}, {"Cancel", "취소"},
    {"Unknown sources", "출처 불명 허용"}, {"Root", "Root"},
    {"Add-on Settings", "애드온 설정"}, {"Run add-ons from Files", "애드온은 파일에서 실행"},
    {"pick a .lua file", ".lua 파일을 고르세요"}, {"Root access", "Root 권한"},
    {"Add-on", "애드온"}, {"Background", "백그라운드"},
    {"Delete this item?", "이 항목을 삭제할까요?"}, {"Delete folder and contents?", "폴더와 내용을 모두 삭제할까요?"},
    {"Create", "만들기"}, {"Not allowed", "허용되지 않음"},
    {"Unknown sources is off", "출처 불명 허용이 꺼져 있음"}, {"Root required", "Root 권한 필요"},
    {"Running add-on", "애드온 실행 중"}, {"Select a language", "언어를 선택하세요"},
    {"English", "영어"}, {"Korean", "한국어"},
    {"turn: select   press: ok   hold: back", "돌리기: 선택   누르기: 확인   길게: 뒤로"}, {"turn: move   press: open   hold: back", "돌리기: 이동   누르기: 열기   길게: 뒤로"},
    {"turn: move   press: change   hold: back", "돌리기: 이동   누르기: 변경   길게: 뒤로"}, {"turn: on/off   press: run   hold: back", "돌리기: 켜기/끄기   누르기: 실행   길게: 뒤로"},
    {"Free", "여유"}, {"Used", "사용"},
    {"Loading...", "불러오는 중..."}, {"boot.loading", "불러오는 중..."},
    {"Extras", "추가 기능"}, {"Where?", "위치"},
    {"DX map", "DX 지도"}, {"Receiver, station and grey line", "수신지·방송국·회색선"},
    {"Clover", "클로버"}, {"Lavender", "라벤더"},
    {"Blue", "블루"}, {"Amber", "앰버"},
    {"Quick items", "퀵 항목"}, {"Quick item ON/OFF", "퀵 항목 켜기/끄기"},
    {"Choose items shown in Quick", "퀵 목록에 보일 항목"}, {"Keep at least one item", "하나 이상은 켜 두세요"},
    {"Press to toggle", "눌러서 켜기/끄기"}, {"Workbench", "작업대"},
    {"World map", "세계 지도"}, {"No station match", "맞는 방송국 없음"},
    {"no coordinates", "좌표 없음"}, {"SFI", "SFI"},
    {"Kp", "Kp"}, {"PM10", "PM10"},
    {"PM2.5", "PM2.5"}, {"turn: station   press: refresh   hold: back", "돌리기: 방송국   누르기: 새로고침   길게: 뒤로"},
    {"OLD DB - DOWNLOAD AGAIN", "구버전 DB - 다시 받기"}, {"NO SCHEDULE", "일정 없음"},
    {"FM HI-CUT", "FM 하이컷"}, {"SECONDARY", "보조"},
    {"Bands", "밴드"}, {"Propagation and band conditions", "전파·밴드 상태"},
    {"WINTER", "겨울"}, {"SUMMER", "여름"},
    {"BEST", "최고"}, {"GOOD", "좋음"},
    {"FAIR", "보통"}, {"POOR", "약함"},
    {"BAD", "나쁨"}, {"VERY BAD", "매우 나쁨"}, {"GREAT", "최상"},
    {"STORM", "폭풍"}, {"DAY", "주간"},
    {"TWILIGHT", "박명"}, {"NIGHT", "야간"},
    {"Jump to", "이동:"}, {"Refresh", "새로고침"},
    {"FM Stereo", "FM 스테레오"}, {"Force mono / stereo", "모노 강제 / 스테레오"},
    {"Get Add-ons", "애드온 받기"}, {"Download from the FoxClover catalog", "FoxClover 카탈로그에서 받기"},
    {"Loading catalog...", "카탈로그 불러오는 중..."}, {"FoxClover catalog", "FoxClover 카탈로그"},
    {"Download failed", "다운로드 실패"}, {"Catalog not loaded", "카탈로그 없음"},
    {"press: load catalog", "누르기: 카탈로그 불러오기"}, {"press: retry   hold: back", "누르기: 다시 시도   길게: 뒤로"},
    {"Installed", "설치됨"}, {"Get", "받기"},
    {"turn: move   press: download   hold: back", "돌리기: 이동   누르기: 받기   길게: 뒤로"},
    {"Downloading & verifying...", "내려받고 검증하는 중..."}, {"LOW MEM", "메모리 부족"},
    {"Wi-Fi not connected", "Wi-Fi 연결 안 됨"}, {"Wi-Fi is off", "Wi-Fi 꺼져 있음"},
    {"Wi-Fi AP mode: no internet", "Wi-Fi AP 모드: 인터넷 없음"}, {"URL not allowed", "허용되지 않은 주소"},
    {"Redirect blocked", "리다이렉트 차단됨"}, {"Bad URL", "잘못된 주소"}, {"Connect failed", "연결 실패"},
    {"Response too large", "응답이 너무 큼"}, {"Empty response", "빈 응답"}, {"Bad catalog", "카탈로그 형식 오류"},
    {"Bad catalog entry", "카탈로그 항목 오류"}, {"No filesystem", "파일 시스템 없음"}, {"Size mismatch", "크기 불일치"},
    {"SHA-256 error", "SHA-256 오류"}, {"SHA-256 mismatch", "SHA-256 불일치"}, {"Write failed", "저장 실패"},
    {"Press button to close", "버튼을 눌러 닫기"},
    {"Error", "오류"},
    {"Current Location (IP)", "현재 위치 (IP)"},
    {"+ Add City", "+ 도시 추가"},
    {"No saved places", "저장한 곳 없음"},
    {"ACTIVE", "사용 중"},
    {"Deleted", "삭제됨"},
    {"Locating...", "위치 찾는 중..."},
    {"TODAY", "오늘"},
    {"NO FORECAST", "예보 없음"},
    {"CACHED", "캐시"},
    {"FEELS", "체감"},
    {"HUM", "습도"},
    {"WND", "풍속"},
    {"hPa", "기압"},
    {"PM2.5 est", "PM2.5 추정"},
    {"PM10 est", "PM10 추정"},
    {"R  BLACKOUT", "R  블랙아웃"},
    {"S  RADIATION", "S  방사선"},
    {"G  GEOMAG", "G  지자기"},
    {"SOURCE", "출처"},
    {"NOAA SWPC", "NOAA SWPC"},
    {"NO DATA", "자료 없음"},
    {"The add-on hit a problem.", "애드온 실행 중 문제가 발생하여"},
    {"It stopped for now.", "잠시 중단했습니다."},
    {"Where", "위치"},
    {"Code", "코드"},
    {"Message", "내용"},
    {"Press button to return to radio", "버튼을 누르면 라디오로 돌아갑니다."},
    {"CLEAR", "맑음"},
    {"RAIN", "비"},
    {"SNOW", "눈"},
    {"FOG", "안개"},
    {"CLOUDY", "흐림"},
    {"HOURLY", "시간별"},
    {"Now", "지금"},
    {"FINE DUST", "미세먼지"},
    {"WIND", "바람"},
    {"HUMIDITY", "습도"},
    {"FEELS LIKE", "체감온도"},
    {"VISIBILITY", "시정"},
    {"PRESSURE", "기압"},
    {"SUN PATH", "태양 궤적"},
    {"KP INDEX", "KP 지수"},
    {"F10.7 SOLAR FLUX", "F10.7 태양플럭스"},
    {"NOAA SCALES", "NOAA 등급"},
    {"SOLAR WIND", "태양풍"},
    {"radio/solar/geo", "전파·태양·지자기"},
    {"no data", "자료 없음"},
    {"KP QUIET", "안정"},
    {"KP ACTIVE", "활성"},
    {"KP STORM", "폭풍"},
    {"day", "주간"},
    {"grayline", "회색선"},
    {"night", "야간"},
    {"closed", "닫힘"},
    {"poor", "나쁨"},
    {"weak", "약함"},
    {"fair", "보통"},
    {"good", "좋음"},
    {"great", "최고"},
    {"HF: storm, bands disturbed", "HF: 폭풍, 밴드 교란"},
    {"HF: poor, geomagnetic storm", "HF: 나쁨, 지자기 폭풍"},
    {"HF: fair, active field", "HF: 보통, 자기장 활성"},
    {"HF: great, high bands open", "HF: 최고, 고대역 개방"},
    {"HF: good, try 20m / 17m", "HF: 좋음, 20m / 17m 시도"},
    {"HF: fair, try 40m / 20m", "HF: 보통, 40m / 20m 시도"},
    {"HF: quiet sun, low bands", "HF: 조용한 태양, 저대역"},
    {"PARTLY CLOUDY", "구름 조금"},
    {"MAINLY CLEAR", "대체로 맑음"},
    {"OVERCAST", "흐림"},
    {"DRIZZLE", "이슬비"},
    {"LIGHT RAIN", "약한 비"},
    {"HEAVY RAIN", "강한 비"},
    {"LIGHT SNOW", "약한 눈"},
    {"HEAVY SNOW", "강한 눈"},
    {"SNOW GRAINS", "싸락눈"},
    {"SHOWERS", "소나기"},
    {"HEAVY SHOWERS", "강한 소나기"},
    {"SNOW SHOWERS", "눈 소나기"},
    {"THUNDERSTORM", "뇌우"},
    {"THUNDER + HAIL", "뇌우·우박"},
    {"FREEZING RAIN", "어는 비"},
    {"FREEZING DRIZZLE", "어는 이슬비"},
    {"UNKNOWN", "알 수 없음"},
};

#define KR_N ((int)(sizeof(KR) / sizeof(KR[0])))

/* ---------------------------------------------------------------- русский */
/* Ключ — английская исходная строка (tr("...")). */
static const kv_t RU[] = {
    {"Settings", "Настройки"}, {"Pro / RF", "Про / RF"},
    {"Pro/RF", "Про/RF"}, {"Extras", "Ещё"},
    {"Where?", "Где?"}, {"DX map", "Карта DX"},
    {"Receiver, station and grey line", "Приёмник, станция, серая линия"}, {"Radio", "Радио"},
    {"Tune", "Настройка"}, {"Audio", "Звук"},
    {"Display", "Экран"}, {"Network", "Сеть"},
    {"Bluetooth", "Bluetooth"}, {"BT", "BT"},
    {"Presets", "Память"}, {"Tools", "Инструменты"},
    {"System", "Система"}, {"Decode", "Деко"},
    {"Clock", "Часы"}, {"Weather", "Погода"},
    {"Files", "Файлы"}, {"Add-ons", "Аддоны"},
    {"Language", "Язык"}, {"Theme", "Тема"},
    {"Clover", "Клевер"}, {"Lavender", "Лаванда"},
    {"Blue", "Синий"}, {"Amber", "Янтарь"},
    {"Band", "Диапазон"}, {"Receive band", "Диапазон приёма"},
    {"Mode", "Режим"}, {"AM / FM / LSB / USB", "AM / FM / LSB / USB"},
    {"Step", "Шаг"}, {"Tuning step", "Шаг настройки"},
    {"Bandwidth", "Полоса"}, {"IF filter", "IF фильтр"},
    {"BFO", "BFO"}, {"SSB offset", "Смещение SSB"},
    {"AGC", "AGC"}, {"Automatic gain", "Автоусиление"},
    {"RDS", "RDS"}, {"Radio text data", "Текст RDS"},
    {"De-emphasis", "Деэмфазис"}, {"FM 50us / 75us", "FM 50us / 75us"},
    {"Seek", "Поиск"}, {"Search next station", "Найти станцию"},
    {"Scan", "Скан"}, {"Spectrum scan of the band", "Скан спектра диапазона"},
    {"ATS", "ATS"}, {"Auto store FM stations", "Автозапись FM"},
    {"ATS list", "Список ATS"}, {"Found stations", "Найденные станции"},
    {"Volume", "Громкость"}, {"Speaker level", "Уровень динамика"},
    {"AVC", "AVC"}, {"AM/SSB max gain", "Макс. усиление AM/SSB"},
    {"Soft mute", "Мягкий мьют"}, {"FM 0-31 dB / AM depth", "FM 0-31 dB / AM"},
    {"Line filter", "Линейный фильтр"}, {"AM audio filter", "AM фильтр звука"},
    {"Hi-Cut", "Hi-Cut"}, {"FM high cut", "FM срез ВЧ"},
    {"Squelch", "Шумодав"}, {"RSSI / SNR mute", "RSSI / SNR мьют"},
    {"Brightness", "Яркость"}, {"Backlight level", "Подсветка"},
    {"Auto brightness", "Авто яркость"}, {"Follow local time", "По местному времени"},
    {"Animations", "Анимации"}, {"Menu motion", "Переход меню"},
    {"Screen off", "Экран выкл"}, {"Idle display timeout", "Таймаут экрана"},
    {"Signal rate", "Скорость сигнала"}, {"RSQ refresh", "Обновление RSQ"},
    {"Wi-Fi", "Wi-Fi"}, {"Access point / station", "Точка доступа / станция"},
    {"Companion link", "Связь с телефоном"}, {"Paired reset", "Сброс спарки"},
    {"Forget paired devices", "Удалить устройства"}, {"Store station", "Сохранить станцию"},
    {"Save current frequency", "Сохр. частоту"}, {"Favorites", "Избранное"},
    {"Saved presets", "Сохранённые"}, {"EiBi", "EiBi"},
    {"Shortwave schedule", "Расписание КВ"}, {"About", "О программе"},
    {"Version and build", "Версия и сборка"}, {"Battery", "Батарея"},
    {"Status battery view", "Вид батареи"}, {"CPU", "CPU"},
    {"Core clock", "Частота"}, {"Time", "Время"},
    {"Set clock", "Установка часов"}, {"UTC offset", "UTC"},
    {"Local time zone", "Часовой пояс"}, {"Unit", "Единицы"},
    {"MHz / kHz", "MHz / kHz"}, {"Power save", "Энергосбережение"},
    {"Lower clock and light", "Ниже частоту и свет"}, {"Back", "Назад"},
    {"Go to Radio", "К радио"}, {"Language pack", "Языковой пакет"},
    {"Large clock display", "Большие часы"}, {"Browse /flash", "/flash"},
    {"New folder", "Новая папка"}, {"Rename", "Переименовать"},
    {"Delete", "Удалить"}, {"Run", "Запуск"},
    {"Open", "Открыть"}, {"Name", "Имя"},
    {"Cancel", "Отмена"}, {"Apply", "Применить"},
    {"View", "Открыть текст"}, {"Unknown sources", "Неизвестные источники"},
    {"Root", "Root"}, {"Add-on Settings", "Настройки аддонов"},
    {"Unknown sources is off", "Неизвестные источники выкл"}, {"Root required", "Нужен Root"},
    {"Language pack failed", "Языковой пакет не установлен"}, {"Select a language", "Выберите язык"},
    {"English", "English"}, {"Korean", "한국어"},
    {"Simplify", "Упростить"}, {"Quick items", "Пункты Quick"},
    {"Quick item ON/OFF", "Quick вкл/выкл"}, {"Choose items shown in Quick", "Пункты быстрого списка"},
    {"Keep at least one item", "Оставьте хотя бы один"}, {"Press to toggle", "Нажать: вкл/выкл"},
    {"turn: select   press: ok   hold: back", "крутить: выбор   нажать: ок   удерж.: назад"}, {"turn: move   press: open   hold: back", "крутить: ход   нажать: откр.   удерж.: назад"},
    {"turn: move   press: change   hold: back", "крутить: ход   нажать: изм.   удерж.: назад"}, {"turn: on/off   press: run   hold: back", "крутить: вкл/выкл   нажать: пуск   удерж.: назад"},
    {"turn: select   press: ok", "крутить: выбор   нажать: ок"}, {"turn: pages   press: back", "крутить: стр.   нажать: назад"},
    {"turn: station   press: refresh   hold: back", "крутить: станция   нажать: обновить   удерж.: назад"}, {"OLD DB - DOWNLOAD AGAIN", "СТАРАЯ БД - СКАЧАТЬ СНОВА"},
    {"NO SCHEDULE", "НЕТ РАСПИСАНИЯ"}, {"Free", "Свободно"},
    {"Used", "Занято"}, {"boot.loading", "Загрузка..."},
    {"No station match", "Нет совпадений станции"}, {"World map", "Карта мира"},
    {"Bands", "Диапазоны"}, {"Propagation and band conditions", "Прохождение и диапазоны"},
    {"WINTER", "ЗИМА"}, {"SUMMER", "ЛЕТО"},
    {"BEST", "ОТЛ"}, {"GOOD", "ХОР"},
    {"FAIR", "СРЕД"}, {"POOR", "СЛАБ"},
    {"BAD", "ПЛОХ"}, {"VERY BAD", "ОЧ.ПЛОХ"}, {"GREAT", "ОТЛ"},
    {"STORM", "БУРЯ"}, {"DAY", "ДЕНЬ"},
    {"TWILIGHT", "СУМЕРКИ"}, {"NIGHT", "НОЧЬ"},
    {"Jump to", "Перейти"}, {"Refresh", "Обновить"},
    {"FM Stereo", "FM Стерео"}, {"Force mono / stereo", "Моно / стерео"},
    {"Get Add-ons", "Скачать аддоны"},
    {"Download from the FoxClover catalog", "Загрузка из каталога FoxClover"},
    {"Loading catalog...", "Загрузка каталога..."}, {"FoxClover catalog", "Каталог FoxClover"},
    {"Download failed", "Ошибка загрузки"}, {"Catalog not loaded", "Каталог не загружен"},
    {"press: load catalog", "Нажмите: загрузить каталог"},
    {"press: retry   hold: back", "Нажатие: повтор   Удерж.: назад"}, {"Installed", "Установлен"},
    {"Get", "Скачать"},
    {"turn: move   press: download   hold: back", "Вращ.: выбор   Нажатие: загрузка   Удерж.: назад"},
    {"Downloading & verifying...", "Загрузка и проверка..."}, {"LOW MEM", "МАЛО ПАМЯТИ"},
    {"Wi-Fi not connected", "Wi-Fi не подключён"}, {"Wi-Fi is off", "Wi-Fi выключен"},
    {"Wi-Fi AP mode: no internet", "Режим AP: нет интернета"}, {"URL not allowed", "Адрес не разрешён"},
    {"Redirect blocked", "Редирект заблокирован"}, {"Bad URL", "Неверный адрес"},
    {"Connect failed", "Ошибка соединения"}, {"Response too large", "Ответ слишком большой"},
    {"Empty response", "Пустой ответ"}, {"Bad catalog", "Плохой каталог"},
    {"Bad catalog entry", "Плохая запись каталога"}, {"No filesystem", "Нет файловой системы"},
    {"Size mismatch", "Размер не совпадает"}, {"SHA-256 error", "Ошибка SHA-256"},
    {"SHA-256 mismatch", "Не совпал SHA-256"}, {"Write failed", "Ошибка записи"},
    {"Press button to close", "Кнопка — закрыть"},
    {"Error", "Ошибка"},
    {"Current Location (IP)", "Текущее место (IP)"},
    {"+ Add City", "+ Добавить город"},
    {"No saved places", "Нет сохранённых мест"},
    {"ACTIVE", "АКТИВНО"},
    {"Deleted", "Удалено"},
    {"Locating...", "Поиск места..."},
    {"TODAY", "СЕГОДНЯ"},
    {"NO FORECAST", "НЕТ ПРОГНОЗА"},
    {"CACHED", "КЭШ"},
    {"FEELS", "ОЩУЩ."},
    {"HUM", "ВЛАЖН."},
    {"WND", "ВЕТЕР"},
    {"hPa", "гПа"},
    {"PM2.5 est", "PM2.5 оц."},
    {"PM10 est", "PM10 оц."},
    {"SFI", "SFI"},
    {"Kp", "Kp"},
    {"R  BLACKOUT", "R  СБОЙ"},
    {"S  RADIATION", "S  РАДИАЦИЯ"},
    {"G  GEOMAG", "G  ГЕОМАГН."},
    {"SOURCE", "ИСТОЧНИК"},
    {"NOAA SWPC", "NOAA SWPC"},
    {"NO DATA", "НЕТ ДАННЫХ"},
    {"The add-on hit a problem.", "Дополнение остановлено из-за ошибки."},
    {"It stopped for now.", "Оно приостановлено."},
    {"Where", "Где"},
    {"Code", "Код"},
    {"Message", "Текст"},
    {"Press button to return to radio", "Нажмите кнопку для возврата к радио."},
    {"CLEAR", "ЯСНО"},
    {"RAIN", "ДОЖДЬ"},
    {"SNOW", "СНЕГ"},
    {"FOG", "ТУМАН"},
    {"CLOUDY", "ОБЛАЧНО"},
    {"HOURLY", "ПО ЧАСАМ"},
    {"Now", "Сейчас"},
    {"FINE DUST", "ПЫЛЬ"},
    {"WIND", "ВЕТЕР"},
    {"HUMIDITY", "ВЛАЖНОСТЬ"},
    {"FEELS LIKE", "ОЩУЩ."},
    {"VISIBILITY", "ВИДИМОСТЬ"},
    {"PRESSURE", "ДАВЛЕНИЕ"},
    {"SUN PATH", "ПУТЬ СОЛНЦА"},
    {"KP INDEX", "ИНДЕКС KP"},
    {"NOAA SCALES", "ШКАЛЫ NOAA"},
    {"SOLAR WIND", "СОЛН. ВЕТЕР"},
    {"KP QUIET", "СПОКОЙНО"},
    {"KP ACTIVE", "АКТИВНО"},
    {"KP STORM", "БУРЯ"},
    {"day", "день"},
    {"grayline", "терминатор"},
    {"night", "ночь"},
};

#define RU_N ((int)(sizeof(RU) / sizeof(RU[0])))

/* ---------------------------------------------------------------- deutsch */
static const kv_t DE[] = {
    {"Settings", "Einstellungen"}, {"Pro / RF", "Profi / HF"},
    {"Pro/RF", "Profi/HF"}, {"Pro / RF tuning", "Profi-HF-Abstimmung"},
    {"Automatic gain (AUTO default)", "Autom. Verstärkung (AUTO)"}, {"FM 0-31 dB / AM depth", "FM 0-31 dB / AM-Tiefe"},
    {"Forecast for your place", "Wetter für deinen Ort"}, {"Language pack failed", "Sprachpaket fehlgeschl."},
    {"Language pack", "Sprachpaket"}, {"Tune", "Tuning"},
    {"Audio", "Audio"}, {"Display", "Anzeige"},
    {"Network", "Netzwerk"}, {"Presets", "Speicher"},
    {"Tools", "Werkzeuge"}, {"System", "System"},
    {"Decode", "Dekoder"}, {"Clock", "Uhr"},
    {"Weather", "Wetter"}, {"Files", "Dateien"},
    {"Add-ons", "Add-ons"}, {"Language", "Sprache"},
    {"Band", "Band"}, {"Receive band", "Empfangsband"},
    {"Mode", "Modus"}, {"Step", "Schritt"},
    {"Tuning step", "Abstimmschritt"}, {"Bandwidth", "Bandbreite"},
    {"IF filter", "ZF-Filter"}, {"SSB offset", "SSB-Versatz"},
    {"Automatic gain", "Autom. Verstärkung"}, {"Seek", "Suchlauf"},
    {"Search next station", "Nächsten Sender suchen"}, {"Spectrum scan of the band", "Spektrum-Scan im Band"},
    {"Auto store FM stations", "FM-Sender autom. speichern"}, {"ATS list", "ATS-Liste"},
    {"Found stations", "Gefundene Sender"}, {"Volume", "Lautstärke"},
    {"Speaker level", "Lautsprecherpegel"}, {"AM/SSB max gain", "AM/SSB Max.-Verstärkung"},
    {"Soft mute", "Soft-Mute"}, {"AM/SSB mute depth", "AM/SSB Dämpfung"},
    {"Line filter", "Netzfilter"}, {"AM audio filter", "AM-Audiofilter"},
    {"Squelch", "Rauschsperre"}, {"RSSI / SNR mute", "RSSI / SNR Stumm"},
    {"Brightness", "Helligkeit"}, {"Backlight level", "Hintergrundbeleuchtung"},
    {"Auto brightness", "Autom. Helligkeit"}, {"Follow local time", "Nach Ortszeit regeln"},
    {"Theme", "Design"}, {"Colour palette", "Farbpalette"},
    {"Animations", "Animationen"}, {"Menu motion", "Menü-Übergänge"},
    {"Screen off", "Bildschirm aus"}, {"Idle display timeout", "Ruhezeit Anzeige"},
    {"Bottom bar", "Fußleiste"}, {"Signal panel mode", "Signalanzeige-Modus"},
    {"Signal rate", "Signalrate"}, {"RSQ refresh", "RSQ-Aktualisierung"},
    {"Wi-Fi", "WLAN"}, {"Access point / station", "AP / Station"},
    {"Bluetooth link", "Bluetooth-Verbindung"}, {"Paired reset", "Kopplung löschen"},
    {"Forget paired devices", "Gekoppelte Geräte entfernen"}, {"Store station", "Sender speichern"},
    {"Save current frequency", "Aktuelle Frequenz speichern"}, {"Favorites", "Favoriten"},
    {"Saved presets", "Gespeicherte Sender"}, {"Shortwave schedule", "Kurzwellen-Sendeplan"},
    {"Splash", "Startbild"}, {"Startup screen", "Startbildschirm"},
    {"About", "Info"}, {"Version and build", "Version und Build"},
    {"Battery", "Akku"}, {"Status battery view", "Akku-Anzeige"},
    {"Core clock", "Prozessortakt"}, {"Time", "Zeit"},
    {"Set clock", "Uhr stellen"}, {"UTC offset", "UTC-Versatz"},
    {"Local time zone", "Lokale Zeitzone"}, {"Unit", "Einheit"},
    {"Power save", "Energiespar."}, {"Lower clock and light", "Takt & Licht senken"},
    {"Decoder", "Dekoder"}, {"Decode Settings", "Dekoder-Optionen"},
    {"Input, save and Wi-Fi", "Eingang, Speicher & WLAN"}, {"Back", "Zurück"},
    {"Go to Radio", "Zum Radio"}, {"Radio text data", "Radiotext-Daten"},
    {"FM high cut", "FM-Höhenfilter"}, {"Large clock display", "Große Uhranzeige"},
    {"Browse /flash", "/flash öffnen"}, {"New folder", "Neuer Ordner"},
    {"Rename", "Umbenennen"}, {"Delete", "Löschen"},
    {"Run", "Starten"}, {"Open", "Öffnen"},
    {"Name", "Name"}, {"Cancel", "Abbrechen"},
    {"Unknown sources", "Unbek. Quellen"}, {"Add-on Settings", "Add-on-Optionen"},
    {"Run add-ons from Files", "Add-ons aus Dateien starten"}, {"pick a .lua file", ".lua-Datei wählen"},
    {"Root access", "Root-Zugriff"}, {"Background", "Hintergrund"},
    {"Delete this item?", "Eintrag wirklich löschen?"}, {"Delete folder and contents?", "Ordner mit Inhalt löschen?"},
    {"Create", "Erstellen"}, {"Not allowed", "Nicht erlaubt"},
    {"Unknown sources is off", "Unbek. Quellen ist aus"}, {"Root required", "Root erforderlich"},
    {"Running add-on", "Add-on läuft"}, {"Select a language", "Sprache wählen"},
    {"English", "Englisch"}, {"Korean", "Koreanisch"},
    {"turn: select   press: ok   hold: back", "Drehen: Wahl   Druck: OK   Halten: Zurück"}, {"turn: move   press: open   hold: back", "Drehen: Bewegen   Druck: Öffnen   Halten: Zurück"},
    {"turn: move   press: change   hold: back", "Drehen: Bewegen   Druck: Ändern   Halten: Zurück"}, {"turn: on/off   press: run   hold: back", "Drehen: Ein/Aus   Druck: Start   Halten: Zurück"},
    {"Free", "Frei"}, {"Used", "Belegt"},
    {"Loading...", "Lädt..."}, {"boot.loading", "Lädt..."},
    {"Extras", "Extras"}, {"Where?", "Wo?"},
    {"DX map", "DX-Karte"}, {"Receiver, station and grey line", "Empfänger, Sender & Dämmerung"},
    {"Clover", "Klee"}, {"Lavender", "Lavendel"},
    {"Blue", "Blau"}, {"Amber", "Bernstein"},
    {"Quick items", "Schnellwahl"}, {"Quick item ON/OFF", "Schnellwahl EIN/AUS"},
    {"Choose items shown in Quick", "Einträge im Schnellmenü"}, {"Keep at least one item", "Mind. einen Eintrag behalten"},
    {"Press to toggle", "Drücken zum Umschalten"}, {"Workbench", "Werkbank"},
    {"World map", "Weltkarte"}, {"No station match", "Kein Sender gefunden"},
    {"no coordinates", "keine Koordinaten"}, {"OLD DB - DOWNLOAD AGAIN", "ALTE DB - NEU LADEN"},
    {"NO SCHEDULE", "KEIN SENDEPLAN"}, {"SECONDARY", "SEKUNDÄR"},
    {"Bands", "Bänder"}, {"Propagation and band conditions", "Ausbreitung & Bandzustand"},
    {"WINTER", "WINTER"}, {"SUMMER", "SOMMER"},
    {"BEST", "BESTENS"}, {"GOOD", "GUT"},
    {"FAIR", "MÄSSIG"}, {"POOR", "SCHWACH"},
    {"BAD", "SCHLECHT"}, {"VERY BAD", "SEHR SCHL."}, {"GREAT", "SUPER"},
    {"STORM", "STURM"}, {"DAY", "TAG"},
    {"TWILIGHT", "DÄMMERUNG"}, {"NIGHT", "NACHT"},
    {"Jump to", "Sprung:"}, {"Refresh", "Neu laden"},
    {"FM Stereo", "FM Stereo"}, {"Force mono / stereo", "Mono / Stereo erzwingen"},
    {"Get Add-ons", "Add-ons holen"},
    {"Download from the FoxClover catalog", "Aus dem FoxClover-Katalog laden"},
    {"Loading catalog...", "Katalog wird geladen..."}, {"FoxClover catalog", "FoxClover-Katalog"},
    {"Download failed", "Download fehlgeschlagen"}, {"Catalog not loaded", "Katalog nicht geladen"},
    {"press: load catalog", "Drücken: Katalog laden"},
    {"press: retry   hold: back", "Drücken: erneut   Halten: zurück"}, {"Installed", "Installiert"},
    {"Get", "Holen"},
    {"turn: move   press: download   hold: back", "Drehen: wählen   Drücken: laden   Halten: zurück"},
    {"Downloading & verifying...", "Laden und Prüfen..."}, {"LOW MEM", "WENIG RAM"},
    {"Wi-Fi not connected", "Wi-Fi nicht verbunden"}, {"Wi-Fi is off", "Wi-Fi ist aus"},
    {"Wi-Fi AP mode: no internet", "Wi-Fi-AP-Modus: kein Internet"},
    {"URL not allowed", "URL nicht erlaubt"}, {"Redirect blocked", "Umleitung blockiert"},
    {"Bad URL", "Ungültige URL"}, {"Connect failed", "Verbindung fehlgeschlagen"},
    {"Response too large", "Antwort zu groß"}, {"Empty response", "Leere Antwort"},
    {"Bad catalog", "Katalog ungültig"}, {"Bad catalog entry", "Katalogeintrag ungültig"},
    {"No filesystem", "Kein Dateisystem"}, {"Size mismatch", "Größe passt nicht"},
    {"SHA-256 error", "SHA-256-Fehler"}, {"SHA-256 mismatch", "SHA-256 weicht ab"},
    {"Write failed", "Schreiben fehlgeschlagen"},
    {"Press button to close", "Taste: schließen"},
    {"Error", "Fehler"},
    {"Current Location (IP)", "Aktueller Ort (IP)"},
    {"+ Add City", "+ Stadt hinzufügen"},
    {"No saved places", "Keine gespeicherten Orte"},
    {"ACTIVE", "AKTIV"},
    {"Deleted", "Gelöscht"},
    {"Locating...", "Ort wird gesucht..."},
    {"TODAY", "HEUTE"},
    {"NO FORECAST", "KEINE VORHERSAGE"},
    {"CACHED", "CACHE"},
    {"FEELS", "GEFÜHLT"},
    {"HUM", "FEUCHTE"},
    {"WND", "WIND"},
    {"hPa", "hPa"},
    {"PM2.5 est", "PM2.5 gesch."},
    {"PM10 est", "PM10 gesch."},
    {"SFI", "SFI"},
    {"Kp", "Kp"},
    {"R  BLACKOUT", "R  AUSFALL"},
    {"S  RADIATION", "S  STRAHLUNG"},
    {"G  GEOMAG", "G  GEOMAG."},
    {"SOURCE", "QUELLE"},
    {"NOAA SWPC", "NOAA SWPC"},
    {"NO DATA", "KEINE DATEN"},
    {"The add-on hit a problem.", "Das Add-on wurde wegen eines Fehlers angehalten."},
    {"It stopped for now.", "Es wurde vorerst gestoppt."},
    {"Where", "Ort"},
    {"Code", "Code"},
    {"Message", "Meldung"},
    {"Press button to return to radio", "Taste drücken, um zum Radio zurückzukehren."},
    {"CLEAR", "KLAR"},
    {"RAIN", "REGEN"},
    {"SNOW", "SCHNEE"},
    {"FOG", "NEBEL"},
    {"CLOUDY", "BEWÖLKT"},
    {"HOURLY", "STÜNDLICH"},
    {"Now", "Jetzt"},
    {"FINE DUST", "FEINSTAUB"},
    {"WIND", "WIND"},
    {"HUMIDITY", "LUFTFEUCHTE"},
    {"FEELS LIKE", "GEFÜHLT"},
    {"VISIBILITY", "SICHT"},
    {"PRESSURE", "DRUCK"},
    {"SUN PATH", "SONNENBAHN"},
    {"KP INDEX", "KP-INDEX"},
    {"NOAA SCALES", "NOAA-STUFEN"},
    {"SOLAR WIND", "SONNENWIND"},
    {"KP QUIET", "RUHIG"},
    {"KP ACTIVE", "AKTIV"},
    {"KP STORM", "STURM"},
    {"day", "Tag"},
    {"grayline", "Graulinie"},
    {"night", "Nacht"},
};
#define DE_N ((int)(sizeof(DE) / sizeof(DE[0])))

/* -------------------------------------------------------------- português */
static const kv_t PT[] = {
    {"Settings", "Configurações"}, {"Pro / RF", "Pro / RF"},
    {"Pro/RF", "Pro/RF"}, {"Pro / RF tuning", "Ajuste fino de RF"},
    {"Automatic gain (AUTO default)", "Ganho autom. (padrão AUTO)"}, {"FM 0-31 dB / AM depth", "FM 0-31 dB / prof. AM"},
    {"Forecast for your place", "Previsão do seu local"}, {"Language pack failed", "Falha no pacote idioma"},
    {"Language pack", "Pacote idioma"}, {"Tune", "Sintonia"},
    {"Audio", "Áudio"}, {"Display", "Tela"},
    {"Network", "Rede"}, {"Presets", "Memórias"},
    {"Tools", "Ferramentas"}, {"System", "Sistema"},
    {"Decode", "Decod."}, {"Clock", "Relógio"},
    {"Weather", "Clima"}, {"Files", "Arquivos"},
    {"Add-ons", "Add-ons"}, {"Language", "Idioma"},
    {"Band", "Banda"}, {"Receive band", "Banda de recepção"},
    {"Mode", "Modo"}, {"Step", "Passo"},
    {"Tuning step", "Passo de sintonia"}, {"Bandwidth", "Largura banda"},
    {"IF filter", "Filtro FI"}, {"SSB offset", "Desvio SSB"},
    {"Automatic gain", "Ganho automático"}, {"Seek", "Busca"},
    {"Search next station", "Buscar próxima estação"}, {"Spectrum scan of the band", "Varredura de espectro"},
    {"Auto store FM stations", "Salvar estações FM autom."}, {"ATS list", "Lista ATS"},
    {"Found stations", "Estações encontradas"}, {"Volume", "Volume"},
    {"Speaker level", "Nível do alto-falante"}, {"AM/SSB max gain", "Ganho máx. AM/SSB"},
    {"Soft mute", "Mudo suave"}, {"AM/SSB mute depth", "Atenuação AM/SSB"},
    {"Line filter", "Filtro linha"}, {"AM audio filter", "Filtro de áudio AM"},
    {"Squelch", "Squelch"}, {"RSSI / SNR mute", "Silenciar RSSI / SNR"},
    {"Brightness", "Brilho"}, {"Backlight level", "Nível da luz de fundo"},
    {"Auto brightness", "Brilho autom."}, {"Follow local time", "Seguir horário local"},
    {"Theme", "Tema"}, {"Colour palette", "Paleta de cores"},
    {"Animations", "Animações"}, {"Menu motion", "Transições do menu"},
    {"Screen off", "Tela apagar"}, {"Idle display timeout", "Tempo de espera tela"},
    {"Bottom bar", "Barra inf."}, {"Signal panel mode", "Modo painel de sinal"},
    {"Signal rate", "Taxa sinal"}, {"RSQ refresh", "Atualização RSQ"},
    {"Wi-Fi", "Wi-Fi"}, {"Access point / station", "AP / estação"},
    {"Bluetooth link", "Link Bluetooth"}, {"Paired reset", "Limpar pares"},
    {"Forget paired devices", "Esquecer dispositivos"}, {"Store station", "Salvar estação"},
    {"Save current frequency", "Salvar freq. atual"}, {"Favorites", "Favoritos"},
    {"Saved presets", "Memórias salvas"}, {"Shortwave schedule", "Grade de ondas curtas"},
    {"Splash", "Abertura"}, {"Startup screen", "Tela inicial"},
    {"About", "Sobre"}, {"Version and build", "Versão e compilação"},
    {"Battery", "Bateria"}, {"Status battery view", "Exibir bateria"},
    {"Core clock", "Clock do núcleo"}, {"Time", "Hora"},
    {"Set clock", "Ajustar relógio"}, {"UTC offset", "Fuso UTC"},
    {"Local time zone", "Fuso horário local"}, {"Unit", "Unidade"},
    {"Power save", "Economia"}, {"Lower clock and light", "Reduzir clock e brilho"},
    {"Decoder", "Decodificador"}, {"Decode Settings", "Config. Decod."},
    {"Input, save and Wi-Fi", "Entrada, salvar e Wi-Fi"}, {"Back", "Voltar"},
    {"Go to Radio", "Ir ao Rádio"}, {"Radio text data", "Dados de texto RDS"},
    {"FM high cut", "Corte agudos FM"}, {"Large clock display", "Relógio em tela grande"},
    {"Browse /flash", "Abrir /flash"}, {"New folder", "Nova pasta"},
    {"Rename", "Renomear"}, {"Delete", "Excluir"},
    {"Run", "Executar"}, {"Open", "Abrir"},
    {"Name", "Nome"}, {"Cancel", "Cancelar"},
    {"Unknown sources", "Fontes desc."}, {"Add-on Settings", "Opções Add-on"},
    {"Run add-ons from Files", "Executar pelos Arquivos"}, {"pick a .lua file", "escolha um .lua"},
    {"Root access", "Acesso Root"}, {"Background", "Segundo plano"},
    {"Delete this item?", "Excluir este item?"}, {"Delete folder and contents?", "Excluir pasta e conteúdo?"},
    {"Create", "Criar"}, {"Not allowed", "Não permitido"},
    {"Unknown sources is off", "Fontes desc. desligado"}, {"Root required", "Root necessário"},
    {"Running add-on", "Executando add-on"}, {"Select a language", "Escolha um idioma"},
    {"English", "Inglês"}, {"Korean", "Coreano"},
    {"turn: select   press: ok   hold: back", "Girar: sel.   Clique: OK   Segurar: voltar"}, {"turn: move   press: open   hold: back", "Girar: mover   Clique: abrir   Segurar: voltar"},
    {"turn: move   press: change   hold: back", "Girar: mover   Clique: mudar   Segurar: voltar"}, {"turn: on/off   press: run   hold: back", "Girar: liga/desl.   Clique: iniciar   Segurar: voltar"},
    {"Free", "Livre"}, {"Used", "Usado"},
    {"Loading...", "Carregando..."}, {"boot.loading", "Carregando..."},
    {"Extras", "Extras"}, {"Where?", "Onde?"},
    {"DX map", "Mapa DX"}, {"Receiver, station and grey line", "Receptor, estação e terminador"},
    {"Clover", "Trevo"}, {"Lavender", "Lavanda"},
    {"Blue", "Azul"}, {"Amber", "Âmbar"},
    {"Quick items", "Itens rápidos"}, {"Quick item ON/OFF", "Ativar item rápido"},
    {"Choose items shown in Quick", "Itens no menu rápido"}, {"Keep at least one item", "Mantenha ao menos um"},
    {"Press to toggle", "Clique para alternar"}, {"Workbench", "Bancada"},
    {"World map", "Mapa-múndi"}, {"No station match", "Nenhuma estação"},
    {"no coordinates", "sem coordenadas"}, {"OLD DB - DOWNLOAD AGAIN", "DB ANTIGO - BAIXAR DE NOVO"},
    {"NO SCHEDULE", "SEM GRADE"}, {"SECONDARY", "SECUNDÁRIO"},
    {"Bands", "Bandas"}, {"Propagation and band conditions", "Propagação e bandas"},
    {"WINTER", "INVERNO"}, {"SUMMER", "VERÃO"},
    {"BEST", "ÓTIMO"}, {"GOOD", "BOM"},
    {"FAIR", "REGULAR"}, {"POOR", "FRACO"},
    {"BAD", "RUIM"}, {"VERY BAD", "MUITO RUIM"}, {"GREAT", "EXCEL."},
    {"STORM", "TEMP."}, {"DAY", "DIA"},
    {"TWILIGHT", "CREPÚSC."}, {"NIGHT", "NOITE"},
    {"Jump to", "Ir para:"}, {"Refresh", "Atualizar"},
    {"FM Stereo", "FM Estéreo"}, {"Force mono / stereo", "Forçar mono / estéreo"},
    {"Get Add-ons", "Obter add-ons"},
    {"Download from the FoxClover catalog", "Baixar do catálogo FoxClover"},
    {"Loading catalog...", "Carregando catálogo..."}, {"FoxClover catalog", "Catálogo FoxClover"},
    {"Download failed", "Falha no download"}, {"Catalog not loaded", "Catálogo não carregado"},
    {"press: load catalog", "Pressione: carregar catálogo"},
    {"press: retry   hold: back", "Pressione: repetir   Segure: voltar"}, {"Installed", "Instalado"},
    {"Get", "Obter"},
    {"turn: move   press: download   hold: back", "Girar: mover   Pressione: baixar   Segure: voltar"},
    {"Downloading & verifying...", "Baixando e verificando..."}, {"LOW MEM", "POUCA MEMÓRIA"},
    {"Wi-Fi not connected", "Wi-Fi não conectado"}, {"Wi-Fi is off", "Wi-Fi desligado"},
    {"Wi-Fi AP mode: no internet", "Modo AP: sem internet"}, {"URL not allowed", "URL não permitida"},
    {"Redirect blocked", "Redirecionamento bloqueado"}, {"Bad URL", "URL inválida"},
    {"Connect failed", "Falha na conexão"}, {"Response too large", "Resposta muito grande"},
    {"Empty response", "Resposta vazia"}, {"Bad catalog", "Catálogo inválido"},
    {"Bad catalog entry", "Entrada inválida"}, {"No filesystem", "Sem sistema de arquivos"},
    {"Size mismatch", "Tamanho não confere"}, {"SHA-256 error", "Erro SHA-256"},
    {"SHA-256 mismatch", "SHA-256 diferente"}, {"Write failed", "Falha ao gravar"},
    {"Press button to close", "Botão: fechar"},
    {"Error", "Erro"},
    {"Current Location (IP)", "Local atual (IP)"},
    {"+ Add City", "+ Adicionar cidade"},
    {"No saved places", "Sem locais salvos"},
    {"ACTIVE", "ATIVO"},
    {"Deleted", "Excluído"},
    {"Locating...", "Localizando..."},
    {"TODAY", "HOJE"},
    {"NO FORECAST", "SEM PREVISÃO"},
    {"CACHED", "CACHE"},
    {"FEELS", "SENSAÇÃO"},
    {"HUM", "UMID."},
    {"WND", "VENTO"},
    {"hPa", "hPa"},
    {"PM2.5 est", "PM2.5 est."},
    {"PM10 est", "PM10 est."},
    {"SFI", "SFI"},
    {"Kp", "Kp"},
    {"R  BLACKOUT", "R  APAGÃO"},
    {"S  RADIATION", "S  RADIAÇÃO"},
    {"G  GEOMAG", "G  GEOMAG."},
    {"SOURCE", "FONTE"},
    {"NOAA SWPC", "NOAA SWPC"},
    {"NO DATA", "SEM DADOS"},
    {"The add-on hit a problem.", "O add-on parou devido a um problema."},
    {"It stopped for now.", "Foi pausado por enquanto."},
    {"Where", "Local"},
    {"Code", "Código"},
    {"Message", "Mensagem"},
    {"Press button to return to radio", "Pressione o botão para voltar ao rádio."},
    {"CLEAR", "LIMPO"},
    {"RAIN", "CHUVA"},
    {"SNOW", "NEVE"},
    {"FOG", "NÉVOA"},
    {"CLOUDY", "NUBLADO"},
    {"HOURLY", "POR HORA"},
    {"Now", "Agora"},
    {"FINE DUST", "PARTÍCULAS"},
    {"WIND", "VENTO"},
    {"HUMIDITY", "UMIDADE"},
    {"FEELS LIKE", "SENSAÇÃO"},
    {"VISIBILITY", "VISIBILIDADE"},
    {"PRESSURE", "PRESSÃO"},
    {"SUN PATH", "TRAJETO DO SOL"},
    {"KP INDEX", "ÍNDICE KP"},
    {"NOAA SCALES", "ESCALAS NOAA"},
    {"SOLAR WIND", "VENTO SOLAR"},
    {"KP QUIET", "CALMO"},
    {"KP ACTIVE", "ATIVO"},
    {"KP STORM", "TEMPESTADE"},
    {"day", "dia"},
    {"grayline", "linha cinza"},
    {"night", "noite"},
};
#define PT_N ((int)(sizeof(PT) / sizeof(PT[0])))

/* --------------------------------------------------------------- 내부 */

/* 내장 언어(ko/ru)는 컴파일된 표에서 바로 찾는다 — .lua 파일이 없어도
   항상 동작한다 (영어는 원문 그대로). */
static const char *builtin_lookup(const char *code, const char *key)
{
    const kv_t *tab = NULL;
    int n = 0;
    if (strcmp(code, "ko") == 0) {
        tab = KR; n = KR_N;
    } else if (strcmp(code, "ru") == 0) {
        tab = RU; n = RU_N;
    } else if (strcmp(code, "de") == 0) {
        tab = DE; n = DE_N;
    } else if (strcmp(code, "pt") == 0) {
        tab = PT; n = PT_N;
    }
    for (int i = 0; i < n; ++i) {
        if (strcmp(tab[i].k, key) == 0) {
            return tab[i].v;
        }
    }
    return NULL;
}

static bool builtin_has(const char *code)
{
    return strcmp(code, "en") == 0 || strcmp(code, "ko") == 0 ||
           strcmp(code, "ru") == 0 || strcmp(code, "de") == 0 ||
           strcmp(code, "pt") == 0;
}

/* 2.2.2: s_str lives in PSRAM (no internal RAM cost). Allocate once; fall back
   to internal malloc only if PSRAM is unavailable. Returns false if neither. */
static bool lang_alloc_table(void)
{
    if (s_str) {
        return true;
    }
    s_str = heap_caps_malloc(sizeof(lang_str_t) * MAX_STR,
                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_str) {
        ESP_LOGW(TAG, "PSRAM alloc failed, using internal RAM");
        s_str = malloc(sizeof(lang_str_t) * MAX_STR);
    }
    if (!s_str) {
        ESP_LOGE(TAG, "language table alloc failed");
        return false;
    }
    return true;
}

static void add_str(const char *key, const char *val)
{
    if (!s_str || s_str_n >= MAX_STR || !key || !val || !key[0]) {
        return;
    }
    for (int i = 0; i < s_str_n; ++i) {
        if (strcmp(s_str[i].key, key) == 0) {
            snprintf(s_str[i].val, VAL_LEN, "%s", val);
            return;
        }
    }
    snprintf(s_str[s_str_n].key, KEY_LEN, "%s", key);
    snprintf(s_str[s_str_n].val, VAL_LEN, "%s", val);
    ++s_str_n;
}

/* -- @name / -- @flag 를 파일 앞부분에서 읽는다 */
static void read_header(const char *path, char *name, size_t nn, char *flag,
                        size_t fn)
{
    char head[400];
    size_t len = 0;
    name[0] = '\0';
    flag[0] = '\0';
    if (!flashfs_read_file(path, head, sizeof(head) - 1, &len)) {
        return;
    }
    char *line = head;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) {
            *nl = '\0';
        }
        if (strncmp(line, "-- @name", 8) == 0) {
            const char *v = line + 8;
            while (*v == ' ') {
                ++v;
            }
            snprintf(name, nn, "%s", v);
        } else if (strncmp(line, "-- @flag", 8) == 0) {
            const char *v = line + 8;
            while (*v == ' ') {
                ++v;
            }
            snprintf(flag, fn, "%s", v);
        }
        line = nl ? nl + 1 : NULL;
    }
}

static void scan_packs(void)
{
    s_list_n = 0;
    static const struct {
        const char *code;
        const char *name;
        const char *flag;
    } builtin[5] = {
        { "en", "English",   "GB" },
        { "ko", "한국어",    "KR" },
        { "ru", "Русский",   "RU" },
        { "de", "Deutsch",   "DE" },
        { "pt", "Português", "PT" },
    };
    for (int i = 0; i < 5; ++i) {
        snprintf(s_list[s_list_n].code, sizeof(s_list[0].code), "%s",
                 builtin[i].code);
        snprintf(s_list[s_list_n].name, sizeof(s_list[0].name), "%s",
                 builtin[i].name);
        snprintf(s_list[s_list_n].flag, sizeof(s_list[0].flag), "%s",
                 builtin[i].flag);
        s_list[s_list_n].builtin = true;
        ++s_list_n;
    }

    static flashfs_entry_t list[FLASHFS_MAX_ENTRIES];
    int n = flashfs_list("lang", list, FLASHFS_MAX_ENTRIES);
    for (int i = 0; i < n && s_list_n < (int)(sizeof(s_list) / sizeof(s_list[0])); ++i) {
        size_t nl = strlen(list[i].name);
        if (list[i].dir || nl < 5 || strcasecmp(list[i].name + nl - 4, ".lua") != 0) {
            continue;
        }
        char code[8];
        snprintf(code, sizeof(code), "%.*s", (int)(nl - 4), list[i].name);
        bool dup = false;
        for (int j = 0; j < s_list_n; ++j) {
            if (strcmp(s_list[j].code, code) == 0) {
                dup = true;
            }
        }
        if (dup) {
            continue;
        }
        char path[64];
        snprintf(path, sizeof(path), "lang/%s", list[i].name);
        char name[24], flag[4];
        read_header(path, name, sizeof(name), flag, sizeof(flag));
        snprintf(s_list[s_list_n].code, sizeof(s_list[0].code), "%s", code);
        snprintf(s_list[s_list_n].name, sizeof(s_list[0].name), "%s",
                 name[0] ? name : code);
        snprintf(s_list[s_list_n].flag, sizeof(s_list[0].flag), "%s",
                 flag[0] ? flag : "UN");
        s_list[s_list_n].builtin = false;
        ++s_list_n;
    }
}

/* ------------------------------------------------------------- Lua 팩 */

static const char *s_lua_script =
    "local t = ...\n"
    "for k, v in pairs(t) do\n"
    "  if type(k) == 'string' and type(v) == 'string' then\n"
    "    out(k, v)\n"
    "  end\n"
    "end\n";

static void lang_hook(lua_State *L, lua_Debug *ar)
{
    (void)ar;
    static int ticks;
    if (++ticks > 200) {
        ticks = 0;
        luaL_error(L, "E_CPU: language pack instruction budget");
    }
}

static int l_out(lua_State *L)
{
    const char *k = luaL_checkstring(L, 1);
    const char *v = luaL_checkstring(L, 2);
    add_str(k, v);
    return 0;
}

static bool load_lua_pack(const char *code)
{
    char path[64];
    snprintf(path, sizeof(path), "lang/%s.lua", code);
    char *src = heap_caps_malloc(32 * 1024, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!src) {
        return false;
    }
    size_t len = 0;
    if (!flashfs_read_file(path, src, 32 * 1024, &len)) {
        heap_caps_free(src);
        return false;
    }
    lua_State *L = luaL_newstate();
    if (!L) {
        heap_caps_free(src);
        return false;
    }
    /* 언어팩도 같은 제한: 표준 라이브러리 전체를 열지 않는다 */
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L, 1);
    /* 명령 예산: 언어팩 하나가 4M 명령을 넘으면 중단한다 */
    lua_sethook(L, lang_hook, LUA_MASKCOUNT, 20000);
    lua_pushcfunction(L, l_out);
    lua_setglobal(L, "out");
    int rc = luaL_loadbufferx(L, src, len, path, "t");
    if (rc == LUA_OK) {
        rc = lua_pcall(L, 0, 1, 0);
    }
    bool ok = false;
    if (rc == LUA_OK && lua_istable(L, -1)) {
        /* 테이블을 pairs 로 순회하며 out(k, v) 를 호출한다.
           (out 을 테이블 하나로 직접 부르면 luaL_checkstring 이 실패한다) */
        if (luaL_loadbufferx(L, s_lua_script, strlen(s_lua_script),
                             "=langpack", "t") == LUA_OK) {
            lua_pushvalue(L, -2);          /* 테이블을 ... 인자로 전달 */
            if (lua_pcall(L, 1, 0, 0) == LUA_OK) {
                ok = true;
            } else {
                ESP_LOGW(TAG, "%s: %s", path, lua_tostring(L, -1));
            }
        } else {
            ESP_LOGW(TAG, "%s: script", path);
        }
    } else if (rc != LUA_OK) {
        ESP_LOGW(TAG, "%s: %s", path, lua_tostring(L, -1));
    }
    lua_close(L);
    heap_caps_free(src);
    return ok;
}

/* ------------------------------------------------------------- 공개 API */

void lang_init(void)
{
    lang_alloc_table();
    scan_packs();
    nvs_handle_t h;
    char code[8] = "en";
    size_t n = sizeof(code);
    if (nvs_open("ui", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_str(h, "lang", code, &n);
        nvs_close(h);
    }
    lang_set(code);
}

int lang_count(void)
{
    return s_list_n;
}

const char *lang_code_at(int i)
{
    return (i >= 0 && i < s_list_n) ? s_list[i].code : "en";
}

const char *lang_name_at(int i)
{
    return (i >= 0 && i < s_list_n) ? s_list[i].name : "English";
}

const char *lang_flag_at(int i)
{
    return (i >= 0 && i < s_list_n) ? s_list[i].flag : "UN";
}

const char *lang_code(void)
{
    return s_code;
}

void lang_rescan(void)
{
    scan_packs();
}

bool lang_set(const char *code)
{
    if (!code || !code[0]) {
        code = "en";
    }
    char use[8];
    snprintf(use, sizeof(use), "%s", code);
    if (!lang_alloc_table()) {
        snprintf(s_code, sizeof(s_code), "en");
        return false;
    }
    s_str_n = 0;
    bool ok = true;
    if (builtin_has(use)) {
        /* en / ko / ru 는 컴파일 내장 표 — 파일시스템·Lua 없이 항상 동작.
           (builtin_lookup 이 s_code 로 직접 찾는다) */
    } else if (!load_lua_pack(use) || s_str_n == 0) {
        /* .lua 팩이 없거나 망가졌다: 깨진 코드를 저장하지 않고 English 로
           폴백한다. */
        ok = false;
        ESP_LOGW(TAG, "language pack %s missing/invalid -> en", use);
    }
    if (!ok) {
        snprintf(use, sizeof(use), "en");
        s_str_n = 0;
    }
    snprintf(s_code, sizeof(s_code), "%s", use);
    nvs_handle_t h;
    if (nvs_open("ui", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "lang", s_code);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "language %s (%d strings)", s_code, s_str_n);
    return ok;
}

const char *lang_str(const char *key, const char *fallback)
{
    if (key) {
        for (int i = 0; s_str && i < s_str_n; ++i) {
            if (strcmp(s_str[i].key, key) == 0) {
                return s_str[i].val;
            }
        }
        const char *b = builtin_lookup(s_code, key);
        if (b) {
            return b;
        }
    }
    return fallback ? fallback : (key ? key : "");
}

const char *tr(const char *en)
{
    return lang_str(en, en);
}

/* /flash 안의 .lua 를 언어팩(/flash/lang/<code>.lua)으로 설치한다.
 *   -- @lang xx 헤더를 쓰고, 없으면 파일 이름을 코드로 쓴다. */
bool lang_install_file(const char *path, char *code_out, size_t n)
{
    if (code_out && n) {
        code_out[0] = '\0';
    }
    if (!path || !path[0]) {
        return false;
    }
    char *buf = heap_caps_malloc(8192, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        return false;
    }
    size_t len = 0;
    if (!flashfs_read_file(path, buf, 8191, &len) || len == 0) {
        heap_caps_free(buf);
        return false;
    }
    buf[len] = '\0';

    char code[8] = {0};
    /* 헤더: -- @lang xx */
    const char *p = buf;
    while (p && *p == '-') {
        const char *e = strchr(p, '\n');
        size_t ln = e ? (size_t)(e - p) : strlen(p);
        if (ln > 8 && strncmp(p, "-- @lang", 8) == 0) {
            const char *v = p + 8;
            while (*v == ' ' || *v == '\t') {
                ++v;
            }
            size_t k = 0;
            while (v < p + ln && k < sizeof(code) - 1 &&
                   (isalnum((unsigned char)*v) || *v == '_' || *v == '-')) {
                code[k++] = (char)tolower((unsigned char)*v++);
            }
            code[k] = '\0';
            break;
        }
        if (!e) {
            break;
        }
        p = e + 1;
    }
    /* 헤더가 없으면 파일 이름에서 */
    if (!code[0]) {
        const char *base = strrchr(path, '/');
        base = base ? base + 1 : path;
        size_t k = 0;
        while (base[k] && k < sizeof(code) - 1 &&
               (isalnum((unsigned char)base[k]) || base[k] == '_' ||
                base[k] == '-')) {
            code[k] = (char)tolower((unsigned char)base[k]);
            ++k;
        }
        code[k] = '\0';
    }
    if (!code[0] || builtin_has(code)) {
        heap_caps_free(buf);
        return false;   /* en/ko/ru/de/pt 는 내장팩: 다른 코드가 필요 */
    }
    /* "lang/xx.lua" 한 번 더 감싸지 않도록 헤더만 보고 바로 쓴다. */
    char out[32];
    snprintf(out, sizeof(out), "lang/%s.lua", code);
    flashfs_mkdir("lang");
    /* 같은 코드가 이미 있으면 덮어쓴다 (임시파일 후 rename). */
    bool ok = flashfs_write_file(out, buf, len, false);
    heap_caps_free(buf);
    if (!ok) {
        return false;
    }
    lang_rescan();
    if (code_out && n) {
        snprintf(code_out, n, "%s", code);
    }
    ESP_LOGI(TAG, "language pack installed: %s", out);
    return true;
}

/* 첫 부팅: /flash/lang 폴더만 준비한다.
 * en / ko / ru 는 펌웨어 내장 표이므로 .lua 예제 파일을 만들지 않는다.
 * 다른 언어는 /flash 어디에 둔 .lua 든 Files → Language pack 으로 설치하고
 * Language 화면을 열 때 다시 검색(rescan)해 바로 목록에 나타난다. */
void lang_install_examples(void)
{
    flashfs_mkdir("lang");
    lang_rescan();
}
