// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - the three display pages (see include/clock/ClockPages.h).
 *
 * Every element on screen is drawn through a small cache (text fields, 7-segment digits, decor rectangles,
 * party tiles). The caches make drawing incremental (no flicker) and they are also the source of the
 * web-interface mirror (ClockPages::frameJson), so the mirror shows exactly what was drawn.
 */

// GruClock: display layout coordinates, bit masks and RGB565 values are clearer inline; style-only rules off
// for this file. All bugprone-* checks stay active.
// NOLINTBEGIN(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-function-cognitive-complexity)

#include "clock/ClockPages.h"

#include <algorithm>
#include <ctime>
#include <cstring>
#include <initializer_list>
#include <Logger.h>

#include "clock/ColorMath.h"
#include "clock/Locate.h"
#include "clock/PerimeterBar.h"
#include "display/DisplayManager.h"
#include "config/ConfigManager.h"
#include "wireless/WiFiManager.h"

extern ConfigManager configManager;
extern WiFiManager* wifiManager;

namespace {

constexpr int16_t SCREEN = 240;
constexpr uint16_t BG = LCD_BLACK;
constexpr uint16_t INFO_FG = LCD_WHITE;
constexpr int16_t CHAR_W = 6;
constexpr int16_t CHAR_H = 8;
constexpr int16_t MARGIN = 10;
constexpr unsigned long TICK_MS = 100;
constexpr unsigned long PARTY_FRAME_MS = 80;
constexpr unsigned long PARTY_TEXT_MS = 400;
constexpr unsigned long PARTY_FORCE_MS = 10UL * 60UL * 1000UL;  // show the party for 10 min when it happens
constexpr unsigned long STARTUP_HOLD_MS = 8000;                 // keep the startup screen (IP) visible
constexpr int32_t SECONDS_PER_HOUR = 3600;
constexpr int32_t SECONDS_PER_MINUTE = 60;
constexpr int MAX_TM_SECOND = 59;  // tm_sec may be 60 (leap second)
constexpr int TM_YEAR_BASE = 1900;
constexpr size_t FIELD_TEXT = 32;
constexpr size_t FIELD_COUNT = 12;
constexpr size_t DIGIT_COUNT = 6;
constexpr size_t DECOR_COUNT = 3;
constexpr size_t PARTY_TILES = 24;

enum class Align : uint8_t { Left, Center, Right };
enum class Screen : uint8_t { None, Info, Page };

struct TextField {
    int16_t x = 0;
    int16_t y = 0;
    int16_t w = 0;
    int16_t h = 0;
    uint8_t size = 0;
    uint16_t color = 0;
    char text[FIELD_TEXT] = {};
    bool valid = false;
};

struct SegDigit {
    int16_t x = 0;
    int16_t y = 0;
    int16_t w = 0;
    int16_t h = 0;
    int16_t t = 0;
    uint16_t color = 0;
    int8_t last = -2;  // -2 unknown (redraw everything), -1 blank, 0..9 digit
};

struct Decor {  // filled (rounded) rectangle: colon dots, separator line
    int16_t x = 0;
    int16_t y = 0;
    int16_t w = 0;
    int16_t h = 0;
    int16_t r = 0;
    uint16_t color = 0;
    bool valid = false;
};

struct PartyText {
    int16_t x = 0;
    int16_t y = 0;
    uint8_t size = 0;
    uint16_t color = 0;
    char text[FIELD_TEXT] = {};
    bool valid = false;
};

// segments a..g -> bits 0..6
constexpr uint8_t SEG_MASK[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
constexpr uint8_t PARTY_ROWS[4] = {0, 1, 4, 5};

// ---- state ----
ClockPage s_page = ClockPage::Clock;
Screen s_screen = Screen::None;
bool s_dirty = true;
int64_t s_slotKey = -1;  // scheduled slot shown now (local day * 86400 + slot start), -1 = re-evaluate
time_t s_rotSecond = -1;  // second the schedule was last evaluated
unsigned long s_pausedUntil = 0;
bool s_paused = false;  // explicit flag: a millis() difference alone breaks after ~24.9 days
uint8_t s_renderedMask = 0;
unsigned long s_lastTick = 0;
unsigned long s_forcedUntil = 0;
bool s_forced = false;
time_t s_lastSecond = -1;
bool s_prevKnown = false;
bool s_prevReached = false;
bool s_partyShown = false;

bool s_targetValid = false;
int64_t s_targetEpoch = 0;
int64_t s_targetDay = 0;
timemath::LocalDateTime s_target;

TextField s_fields[FIELD_COUNT];
SegDigit s_digits[DIGIT_COUNT];
Decor s_decor[DECOR_COUNT];
int8_t s_dateLayout = 0;
int8_t s_clockLayout = 0;

// party
unsigned long s_partyFrame = 0;
unsigned long s_partyText = 0;
uint32_t s_partyCount = 0;
uint16_t s_partyHue = 0;
uint16_t s_tiles[PARTY_TILES] = {};
PartyText s_partyTexts[2];

// seconds bar around the screen edge (clock page, seconds hidden)
constexpr int16_t BAR_THICKNESS = 4;
int32_t s_barDrawn = 0;          // drawn length along the path (pixels)
uint16_t s_barColor = 0;
time_t s_barEpoch = -1;          // second of the last update
unsigned long s_barSecStartMs = 0;

auto gfx() -> Arduino_GFX* { return DisplayManager::getGfx(); }

void resetCaches() {
    for (auto& f : s_fields) {
        f = TextField();
    }
    for (auto& d : s_digits) {
        d = SegDigit();
    }
    for (auto& d : s_decor) {
        d = Decor();
    }
    for (auto& t : s_tiles) {
        t = BG;
    }
    for (auto& t : s_partyTexts) {
        t = PartyText();
    }
    s_barDrawn = 0;
    s_dateLayout = 0;
    // s_clockLayout is kept: after clearAll() the screen is already black, a second clear is not needed
    s_lastSecond = -1;
    s_partyCount = 0;
}

void clearAll() {
    gfx()->fillScreen(BG);
    resetCaches();
}

void printText(int16_t x, int16_t y, uint8_t size, uint16_t color, const char* text) {
    Arduino_GFX* g = gfx();
    g->setTextWrap(false);
    g->setTextSize(size);
    g->setTextColor(color, BG);
    g->setCursor(x, y);
    g->print(text);
}

void drawField(size_t idx, int16_t anchorX, int16_t y, uint8_t size, Align align, const char* text, uint16_t color) {
    if (idx >= FIELD_COUNT) {
        return;
    }
    TextField& f = s_fields[idx];
    char clipped[FIELD_TEXT];
    strncpy(clipped, text, FIELD_TEXT - 1);
    clipped[FIELD_TEXT - 1] = '\0';

    const auto len = static_cast<int16_t>(strlen(clipped));
    const auto w = static_cast<int16_t>(len * CHAR_W * size);
    const auto h = static_cast<int16_t>(CHAR_H * size);
    int16_t x = anchorX;
    if (align == Align::Center) {
        x = static_cast<int16_t>((SCREEN - w) / 2);
    } else if (align == Align::Right) {
        x = static_cast<int16_t>(anchorX - w);
    }
    if (f.valid && f.x == x && f.y == y && f.w == w && f.h == h && f.color == color &&
        strcmp(f.text, clipped) == 0) {
        return;
    }
    if (f.valid && (f.x != x || f.y != y || f.w != w || f.h != h)) {
        gfx()->fillRect(f.x, f.y, f.w, f.h, BG);
    }
    printText(x, y, size, color, clipped);

    f.x = x;
    f.y = y;
    f.w = w;
    f.h = h;
    f.size = size;
    f.color = color;
    strncpy(f.text, clipped, FIELD_TEXT - 1);
    f.text[FIELD_TEXT - 1] = '\0';
    f.valid = true;
}

void hideField(size_t idx) {
    if (idx < FIELD_COUNT && s_fields[idx].valid) {
        const TextField& f = s_fields[idx];
        gfx()->fillRect(f.x, f.y, f.w, f.h, BG);
        s_fields[idx] = TextField();
    }
}

void setupDigit(size_t idx, int16_t x, int16_t y, int16_t w, int16_t h, int16_t t) {
    SegDigit& d = s_digits[idx];
    if (d.x != x || d.y != y || d.w != w || d.h != h || d.t != t) {
        d.x = x;
        d.y = y;
        d.w = w;
        d.h = h;
        d.t = t;
        d.last = -2;
    }
}

void segmentRects(const SegDigit& d, int16_t rects[7][4]) {
    const int16_t t = d.t;
    const auto len = static_cast<int16_t>((d.h - 3 * t) / 2);
    const int16_t r[7][4] = {
        {static_cast<int16_t>(d.x + t), d.y, static_cast<int16_t>(d.w - 2 * t), t},
        {static_cast<int16_t>(d.x + d.w - t), static_cast<int16_t>(d.y + t), t, len},
        {static_cast<int16_t>(d.x + d.w - t), static_cast<int16_t>(d.y + 2 * t + len), t, len},
        {static_cast<int16_t>(d.x + t), static_cast<int16_t>(d.y + 2 * t + 2 * len), static_cast<int16_t>(d.w - 2 * t), t},
        {d.x, static_cast<int16_t>(d.y + 2 * t + len), t, len},
        {d.x, static_cast<int16_t>(d.y + t), t, len},
        {static_cast<int16_t>(d.x + t), static_cast<int16_t>(d.y + t + len), static_cast<int16_t>(d.w - 2 * t), t},
    };
    memcpy(rects, r, sizeof(r));
}

void drawDigit(size_t idx, int8_t digit, uint16_t color) {
    SegDigit& d = s_digits[idx];
    const bool full = d.last == -2 || d.color != color;
    if (!full && d.last == digit) {
        return;
    }
    const uint8_t mask = digit < 0 ? 0 : SEG_MASK[digit];
    const uint8_t old = d.last < 0 ? 0 : SEG_MASK[d.last];
    int16_t rects[7][4];
    segmentRects(d, rects);
    const auto r = static_cast<int16_t>(d.t / 3);
    for (int s = 0; s < 7; ++s) {
        const bool on = ((mask >> s) & 1U) != 0;
        const bool was = ((old >> s) & 1U) != 0;
        if (full || on != was) {
            gfx()->fillRoundRect(rects[s][0], rects[s][1], rects[s][2], rects[s][3], r, on ? color : BG);
        }
    }
    d.last = digit;
    d.color = color;
}

void drawDecor(size_t idx, int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color) {
    Decor& d = s_decor[idx];
    if (d.valid && d.x == x && d.y == y && d.w == w && d.h == h && d.r == r && d.color == color) {
        return;
    }
    if (r > 0) {
        gfx()->fillRoundRect(x, y, w, h, r, color);
    } else {
        gfx()->fillRect(x, y, w, h, color);
    }
    d.x = x;
    d.y = y;
    d.w = w;
    d.h = h;
    d.r = r;
    d.color = color;
    d.valid = true;
}

void formatThousands(int64_t value, char* out, size_t len) {
    char raw[24];
    snprintf(raw, sizeof raw, "%lld", static_cast<long long>(value < 0 ? 0 : value));
    const size_t n = strlen(raw);
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < len; ++i) {
        if (i > 0 && (n - i) % 3 == 0 && o + 2 < len) {
            out[o++] = '.';
        }
        out[o++] = raw[i];
    }
    out[o] = '\0';
}

auto pageEnabled(ClockPage p) -> bool {
    uint8_t mask = configManager.pages_mask & ALL_PAGES_MASK;
    if (mask == 0) {
        mask = ALL_PAGES_MASK;
    }
    return ((mask >> static_cast<uint8_t>(p)) & 1U) != 0;
}

auto nextEnabledPage(ClockPage from) -> ClockPage {
    for (uint8_t i = 1; i <= PAGE_COUNT; ++i) {
        const auto p = static_cast<ClockPage>((static_cast<uint8_t>(from) + i) % PAGE_COUNT);
        if (pageEnabled(p)) {
            return p;
        }
    }
    return from;
}

auto pageSeconds(uint8_t page) -> uint16_t {
    const uint16_t seconds = configManager.page_durations[page % PAGE_COUNT];
    return seconds < MIN_PAGE_SECONDS || seconds > MAX_PAGE_SECONDS ? DEFAULT_PAGE_SECONDS : seconds;
}

// Page the wall-clock schedule shows at `now` (see timemath::pageSlotAt: the cycle of the enabled pages starts
// at local midnight), so clocks with the same settings switch together however far apart they booted.
// `key` changes with every scheduled switch.
auto scheduledPage(time_t now, int64_t& key) -> int {
    struct tm lt {};
    localtime_r(&now, &lt);
    uint16_t durations[PAGE_COUNT];
    uint8_t mask = 0;
    for (uint8_t i = 0; i < PAGE_COUNT; ++i) {
        durations[i] = pageSeconds(i);
        if (pageEnabled(static_cast<ClockPage>(i))) {
            mask |= static_cast<uint8_t>(1U << i);
        }
    }
    const int32_t secondOfDay =
        lt.tm_hour * SECONDS_PER_HOUR + lt.tm_min * SECONDS_PER_MINUTE + std::min(lt.tm_sec, MAX_TM_SECOND);
    const timemath::PageSlot slot = timemath::pageSlotAt(secondOfDay, durations, PAGE_COUNT, mask);
    key = timemath::daysFromCivil(lt.tm_year + TM_YEAR_BASE, lt.tm_mon + 1, lt.tm_mday) * timemath::SECONDS_PER_DAY +
          slot.start;
    return slot.page;
}

auto pageColor(ClockPage p, int second, time_t now) -> uint16_t {
    const PageStyle& style = configManager.page_styles[static_cast<uint8_t>(p) % PAGE_COUNT];
    return colormath::colorFor(static_cast<colormath::ColorMode>(style.mode), style.color, second,
                               static_cast<int64_t>(now), configManager.color_rotate_seconds);
}

void titleCp437(char* out, size_t len) {
    const char* title = configManager.countdown_title.empty() ? DEFAULT_COUNTDOWN_TITLE
                                                              : configManager.countdown_title.c_str();
    timemath::utf8ToCp437(title, out, len);
}

auto computeState(time_t now) -> CountdownState {
    CountdownState st;
    st.timeValid = static_cast<int64_t>(now) > timemath::MIN_VALID_EPOCH;
    st.configured = s_targetValid;
    st.targetEpoch = s_targetEpoch;
    if (!st.configured || !st.timeValid) {
        return st;
    }
    struct tm lt {};
    localtime_r(&now, &lt);
    const int64_t today = timemath::daysFromCivil(lt.tm_year + TM_YEAR_BASE, lt.tm_mon + 1, lt.tm_mday);
    st.countdown = timemath::computeCountdown(static_cast<int64_t>(now), s_targetEpoch, today, s_targetDay);
    return st;
}

void fillBarRange(int32_t from, int32_t to, uint16_t color) {
    perimeterbar::Rect rects[perimeterbar::MAX_RECTS];
    const size_t n = perimeterbar::segmentRects(SCREEN, BAR_THICKNESS, from, to, rects);
    for (size_t i = 0; i < n; ++i) {
        gfx()->fillRect(rects[i].x, rects[i].y, rects[i].w, rects[i].h, color);
    }
}

// Grows the bar smoothly (every tick) so that one lap around the screen takes exactly one minute.
void updateSecondsBar(time_t now, unsigned long nowMs) {
    if (now != s_barEpoch) {
        s_barEpoch = now;
        s_barSecStartMs = nowMs;
    }
    struct tm lt {};
    localtime_r(&now, &lt);
    unsigned long sub = nowMs - s_barSecStartMs;
    if (sub > 999) {
        sub = 999;
    }
    const int32_t target =
        perimeterbar::lengthForMillis(SCREEN, static_cast<int32_t>(lt.tm_sec * 1000 + static_cast<int32_t>(sub)));
    const uint16_t color = pageColor(ClockPage::Clock, lt.tm_sec, now);
    if (target < s_barDrawn) {  // new minute: start a new lap
        fillBarRange(0, s_barDrawn, BG);
        s_barDrawn = 0;
    }
    if (color != s_barColor && s_barDrawn > 0) {
        fillBarRange(0, s_barDrawn, color);  // dynamic colors: recolor what is already there
    }
    s_barColor = color;
    if (target > s_barDrawn) {
        fillBarRange(s_barDrawn, target, color);
        s_barDrawn = target;
    }
}

// ---- screens ----

void drawInfoScreen() {
    if (s_screen != Screen::Info) {
        clearAll();
        s_screen = Screen::Info;
    }
    const bool ap = wifiManager != nullptr && wifiManager->isApMode();
    if (ap) {
        drawField(0, 0, 40, 3, Align::Center, "Kein WLAN", INFO_FG);
        drawField(1, 0, 90, 2, Align::Center, "Verbinde dich mit", INFO_FG);
        drawField(2, 0, 118, 3, Align::Center, "GeekMagic", INFO_FG);
        drawField(3, 0, 170, 2, Align::Center, "192.168.4.1", INFO_FG);
    } else {
        drawField(0, 0, 60, 3, Align::Center, "Warte auf", INFO_FG);
        drawField(1, 0, 90, 3, Align::Center, "Uhrzeit...", INFO_FG);
        hideField(2);
        const String ip = WiFi.localIP().toString();
        drawField(3, 0, 170, 2, Align::Center, ip.c_str(), INFO_FG);
    }
}

void drawClockPage(const struct tm& lt, uint16_t fg) {
    const bool showSeconds = configManager.clock_show_seconds;
    const int8_t layout = showSeconds ? 1 : 2;
    if (s_clockLayout != layout) {
        gfx()->fillScreen(BG);
        resetCaches();
        s_clockLayout = layout;
    }
    // HH:MM large (48x96 digits); with seconds hidden the time is centered vertically
    const int16_t y = showSeconds ? 34 : 72;
    setupDigit(0, 6, y, 48, 96, 10);
    setupDigit(1, 62, y, 48, 96, 10);
    setupDigit(2, 130, y, 48, 96, 10);
    setupDigit(3, 186, y, 48, 96, 10);
    drawDigit(0, static_cast<int8_t>(lt.tm_hour / 10), fg);
    drawDigit(1, static_cast<int8_t>(lt.tm_hour % 10), fg);
    drawDigit(2, static_cast<int8_t>(lt.tm_min / 10), fg);
    drawDigit(3, static_cast<int8_t>(lt.tm_min % 10), fg);

    // colon: steady, or blinking (on in even seconds) when enabled
    const bool colonOn = !configManager.clock_blink_colon || (lt.tm_sec % 2) == 0;
    const uint16_t colonColor = colonOn ? fg : BG;
    drawDecor(0, 115, static_cast<int16_t>(y + 26), 10, 10, 3, colonColor);
    drawDecor(1, 115, static_cast<int16_t>(y + 60), 10, 10, 3, colonColor);

    if (showSeconds) {
        setupDigit(4, 91, 152, 26, 50, 6);
        setupDigit(5, 123, 152, 26, 50, 6);
        drawDigit(4, static_cast<int8_t>(lt.tm_sec / 10), fg);
        drawDigit(5, static_cast<int8_t>(lt.tm_sec % 10), fg);
    }
}

void drawDatePage(const struct tm& lt, uint16_t fg) {
    drawField(0, 0, 16, 3, Align::Center, timemath::weekdayNameDe(lt.tm_wday), fg);
    // day of month: big digits, one centered digit for 1..9
    const int day = lt.tm_mday;
    const int8_t layout = day < 10 ? 1 : 2;
    if (s_dateLayout != layout) {
        gfx()->fillRect(MARGIN, 50, SCREEN - 2 * MARGIN, 116, BG);
        s_dateLayout = layout;
        if (layout == 1) {
            setupDigit(0, 90, 52, 60, 110, 12);
            s_digits[1] = SegDigit();
        } else {
            setupDigit(0, 54, 52, 60, 110, 12);
            setupDigit(1, 126, 52, 60, 110, 12);
        }
        s_digits[0].last = -2;
        s_digits[1].last = -2;
    }
    if (layout == 1) {
        drawDigit(0, static_cast<int8_t>(day), fg);
    } else {
        drawDigit(0, static_cast<int8_t>(day / 10), fg);
        drawDigit(1, static_cast<int8_t>(day % 10), fg);
    }
    drawField(1, 0, 178, 3, Align::Center, timemath::monthNameDe(lt.tm_mon + 1), fg);
    char year[8];
    snprintf(year, sizeof year, "%d", lt.tm_year + TM_YEAR_BASE);
    drawField(2, 0, 210, 3, Align::Center, year, fg);
}

void drawCountdownPage(const CountdownState& st, uint16_t fg) {
    char title[FIELD_TEXT];
    titleCp437(title, sizeof title);
    const uint8_t titleSize = strlen(title) * CHAR_W * 3 <= static_cast<size_t>(SCREEN - 2 * MARGIN) ? 3 : 2;
    drawField(0, 0, 8, titleSize, Align::Center, title, fg);

    if (!st.configured) {
        drawField(1, 0, 80, 2, Align::Center, "Kein Zieldatum", fg);
        drawField(2, 0, 120, 2, Align::Center, "im Webinterface", fg);
        drawField(3, 0, 144, 2, Align::Center, "eintragen", fg);
        return;
    }

    char line[FIELD_TEXT];
    snprintf(line, sizeof line, "%02d.%02d.%04d %02d:%02d", s_target.day, s_target.month, s_target.year,
             s_target.hour, s_target.minute);
    drawField(1, 0, 40, 2, Align::Center, line, fg);
    drawDecor(2, MARGIN, 62, SCREEN - 2 * MARGIN, 1, 0, fg);

    const timemath::Countdown& c = st.countdown;
    const char* labels[4] = {"Tage", "Arbeitstage", "Stunden", "Minuten"};
    const int64_t values[4] = {c.days, c.workdays, c.hours, c.minutes};
    for (size_t i = 0; i < 4; ++i) {
        const auto y = static_cast<int16_t>(74 + 24 * i);
        drawField(2 + i, MARGIN, y, 2, Align::Left, labels[i], fg);
        char num[FIELD_TEXT];
        formatThousands(values[i], num, sizeof num);
        drawField(6 + i, SCREEN - MARGIN, y, 2, Align::Right, num, fg);
    }
    char hms[FIELD_TEXT];
    timemath::formatHms(c.totalSeconds, hms, sizeof hms);
    const uint8_t hmsSize = strlen(hms) <= 9 ? 4 : 3;
    drawField(10, 0, hmsSize == 4 ? 184 : 190, hmsSize, Align::Center, hms, fg);
}

void drawPartyText(size_t idx, int16_t x, int16_t y, uint8_t size, uint16_t color, const char* text) {
    printText(x, y, size, color, text);
    PartyText& t = s_partyTexts[idx];
    t.x = x;
    t.y = y;
    t.size = size;
    t.color = color;
    strncpy(t.text, text, FIELD_TEXT - 1);
    t.text[FIELD_TEXT - 1] = '\0';
    t.valid = true;
}

void drawParty(unsigned long nowMs) {
    if (s_partyCount == 0) {
        gfx()->fillScreen(BG);
        s_partyFrame = 0;
        s_partyText = 0;
    }
    // disco floor: 6x6 tiles of 40 px, rows 2 and 3 are the text band
    if (s_partyCount == 0 || nowMs - s_partyFrame >= PARTY_FRAME_MS) {
        s_partyFrame = nowMs;
        const bool strobe = s_partyCount % 30 == 15;
        const size_t tiles = (s_partyCount == 0 || strobe || s_partyCount % 30 == 16) ? PARTY_TILES : 5;
        for (size_t i = 0; i < tiles; ++i) {
            const size_t tile = tiles == PARTY_TILES ? i : static_cast<size_t>(random(PARTY_TILES));
            const auto x = static_cast<int16_t>((tile % 6) * 40);
            const auto y = static_cast<int16_t>(PARTY_ROWS[tile / 6] * 40);
            const uint16_t color = strobe ? LCD_WHITE : colormath::hsvToRgb565(static_cast<uint16_t>(random(360)));
            gfx()->fillRect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), 36, 36, color);
            s_tiles[tile] = color;
        }
        ++s_partyCount;
    }
    if (s_partyText == 0 || nowMs - s_partyText >= PARTY_TEXT_MS) {
        s_partyText = nowMs;
        s_partyHue = static_cast<uint16_t>((s_partyHue + 47) % 360);
        char title[FIELD_TEXT];
        titleCp437(title, sizeof title);
        for (char* p = title; *p != '\0'; ++p) {
            if (*p >= 'a' && *p <= 'z') {
                *p = static_cast<char>(*p - 'a' + 'A');
            }
        }
        const uint8_t size = strlen(title) * CHAR_W * 3 <= static_cast<size_t>(SCREEN - 2 * MARGIN) ? 3 : 2;
        const auto w = static_cast<int16_t>(strlen(title) * CHAR_W * size);
        drawPartyText(0, static_cast<int16_t>((SCREEN - w) / 2), size == 3 ? 92 : 96, size,
                      colormath::hsvToRgb565(s_partyHue), title);
        drawPartyText(1, static_cast<int16_t>((SCREEN - 7 * CHAR_W * 2) / 2), 128, 2,
                      colormath::hsvToRgb565(static_cast<uint16_t>((s_partyHue + 180) % 360)), "ist da!");
    }
}

// ---- mirror export ----

void appendBytes(String& out, const char* text) {
    out += '[';
    bool first = true;
    for (const auto* p = reinterpret_cast<const unsigned char*>(text); *p != 0; ++p) {
        if (!first) {
            out += ',';
        }
        out += static_cast<unsigned>(*p);
        first = false;
    }
    out += ']';
}

void appendNums(String& out, std::initializer_list<long> nums) {
    bool first = true;
    for (long n : nums) {
        if (!first) {
            out += ',';
        }
        out += n;
        first = false;
    }
}

}  // namespace

void ClockPages::begin() {
    onConfigChanged();
    s_pausedUntil = millis() + STARTUP_HOLD_MS;
    s_paused = true;
    s_slotKey = -1;
    s_dirty = true;
    s_screen = Screen::None;
    Logger::info("Clock pages started", "ClockPages");
}

void ClockPages::pauseFor(uint32_t ms) {
    s_pausedUntil = millis() + ms;
    s_paused = true;
    s_dirty = true;
}

void ClockPages::requestFullRedraw() { s_dirty = true; }

void ClockPages::onConfigChanged() {
    s_targetValid = false;
    timemath::LocalDateTime dt;
    if (!configManager.countdown_target.empty() &&
        timemath::parseLocalDateTime(configManager.countdown_target.c_str(), dt)) {
        struct tm t {};
        t.tm_year = dt.year - TM_YEAR_BASE;
        t.tm_mon = dt.month - 1;
        t.tm_mday = dt.day;
        t.tm_hour = dt.hour;
        t.tm_min = dt.minute;
        t.tm_isdst = -1;
        const time_t epoch = mktime(&t);
        if (epoch != static_cast<time_t>(-1)) {
            s_target = dt;
            s_targetEpoch = static_cast<int64_t>(epoch);
            s_targetDay = timemath::daysFromCivil(dt.year, dt.month, dt.day);
            s_targetValid = true;
        }
    }
    s_prevKnown = false;  // a new target never triggers the "just reached" party by itself
    s_forced = false;
    if (!pageEnabled(s_page)) {
        s_page = nextEnabledPage(s_page);
    }
    s_slotKey = -1;  // pages or durations may have changed: follow the new schedule at once
    s_dirty = true;
}

void ClockPages::showPage(ClockPage page) {
    s_page = page;
    scheduledPage(time(nullptr), s_slotKey);  // keep it until the next scheduled switch
    s_rotSecond = -1;
    s_forced = false;
    s_dirty = true;
}

auto ClockPages::currentPage() -> ClockPage { return s_page; }

auto ClockPages::countdownState() -> CountdownState { return computeState(time(nullptr)); }

auto ClockPages::allEnabledPagesRendered() -> bool {
    uint8_t mask = configManager.pages_mask & ALL_PAGES_MASK;
    if (mask == 0) {
        mask = ALL_PAGES_MASK;
    }
    return (s_renderedMask & mask) == mask;
}

void ClockPages::frameJson(String& out) {
    out = "";
    out.reserve(2600);
    const bool other = s_paused || DisplayManager::isGifPlaying() || locate::active() || s_screen == Screen::None;
    out += F("{\"screen\":\"");
    out += other ? "other" : (s_screen == Screen::Info ? "info" : "page");
    out += F("\",\"page\":");
    out += static_cast<int>(s_page);
    out += F(",\"party\":");
    out += s_partyShown ? "true" : "false";
    out += F(",\"els\":[");
    bool first = true;
    auto sep = [&out, &first]() {
        if (!first) {
            out += ',';
        }
        first = false;
    };
    if (!other) {
        for (const auto& d : s_decor) {
            if (d.valid) {
                sep();
                out += F("[\"r\",");
                appendNums(out, {d.x, d.y, d.w, d.h, d.r, d.color});
                out += ']';
            }
        }
        if (s_barDrawn > 0) {
            perimeterbar::Rect rects[perimeterbar::MAX_RECTS];
            const size_t n = perimeterbar::segmentRects(SCREEN, BAR_THICKNESS, 0, s_barDrawn, rects);
            for (size_t i = 0; i < n; ++i) {
                sep();
                out += F("[\"r\",");
                appendNums(out, {rects[i].x, rects[i].y, rects[i].w, rects[i].h, 0, s_barColor});
                out += ']';
            }
        }
        for (const auto& d : s_digits) {
            if (d.last >= -1 && d.w > 0) {
                sep();
                out += F("[\"d\",");
                appendNums(out, {d.x, d.y, d.w, d.h, d.t, d.last, d.color});
                out += ']';
            }
        }
        for (const auto& f : s_fields) {
            if (f.valid) {
                sep();
                out += F("[\"t\",");
                appendNums(out, {f.x, f.y, f.size, f.color});
                out += ',';
                appendBytes(out, f.text);
                out += ']';
            }
        }
        if (s_partyShown) {
            for (size_t i = 0; i < PARTY_TILES; ++i) {
                sep();
                out += F("[\"r\",");
                appendNums(out, {static_cast<long>((i % 6) * 40 + 2), static_cast<long>(PARTY_ROWS[i / 6] * 40 + 2),
                                 36, 36, 0, s_tiles[i]});
                out += ']';
            }
            for (const auto& t : s_partyTexts) {
                if (t.valid) {
                    sep();
                    out += F("[\"t\",");
                    appendNums(out, {t.x, t.y, t.size, t.color});
                    out += ',';
                    appendBytes(out, t.text);
                    out += ']';
                }
            }
        }
    }
    out += F("]}");
}

void ClockPages::loop() {
    const unsigned long nowMs = millis();

    if (DisplayManager::isGifPlaying() || locate::active()) {
        s_dirty = true;
        return;
    }
    if (s_paused) {
        if (static_cast<long>(nowMs - s_pausedUntil) < 0) {
            return;
        }
        s_paused = false;
    }

    const bool partyRunning = s_screen == Screen::Page && s_page == ClockPage::Countdown && s_prevReached;
    const bool partyDue =
        partyRunning && (nowMs - s_partyFrame >= PARTY_FRAME_MS || nowMs - s_partyText >= PARTY_TEXT_MS);
    if (!s_dirty && !partyDue && nowMs - s_lastTick < TICK_MS) {
        return;
    }
    s_lastTick = nowMs;

    const time_t now = time(nullptr);
    const CountdownState st = computeState(now);

    if (!st.timeValid) {
        if (s_dirty) {
            s_screen = Screen::None;
            s_dirty = false;
        }
        s_partyShown = false;
        drawInfoScreen();
        return;
    }

    // countdown just reached while running -> party on the countdown page for 10 minutes
    const bool reached = st.configured && st.countdown.reached;
    if (st.configured && s_prevKnown && reached && !s_prevReached) {
        Logger::info("Countdown reached - party!", "ClockPages");
        s_forced = true;
        s_forcedUntil = nowMs + PARTY_FORCE_MS;
        if (s_page != ClockPage::Countdown) {
            s_page = ClockPage::Countdown;
            s_dirty = true;
        }
    }
    if (reached != s_prevReached) {
        s_dirty = true;  // switch between countdown and party layout
    }
    s_prevKnown = st.configured;
    s_prevReached = reached;

    // page rotation on the wall clock: every page has its own duration, the cycle starts at local midnight
    if (s_forced && static_cast<long>(nowMs - s_forcedUntil) >= 0) {
        s_forced = false;
        s_slotKey = -1;  // back to the schedule right away
    }
    if (!s_forced && (now != s_rotSecond || s_slotKey < 0)) {
        s_rotSecond = now;
        int64_t key = 0;
        const int page = scheduledPage(now, key);
        if (page >= 0 && (key != s_slotKey || !pageEnabled(s_page))) {
            s_slotKey = key;
            if (static_cast<ClockPage>(page) != s_page) {
                s_page = static_cast<ClockPage>(page);
                s_dirty = true;
            }
        }
    }

    if (s_dirty || s_screen != Screen::Page) {
        clearAll();
        s_screen = Screen::Page;
        s_dirty = false;
    }

    if (s_page == ClockPage::Countdown && reached) {
        s_partyShown = true;
        drawParty(nowMs);
        s_renderedMask |= static_cast<uint8_t>(1U << static_cast<uint8_t>(ClockPage::Countdown));
        return;
    }
    s_partyShown = false;
    if (s_page == ClockPage::Clock && !configManager.clock_show_seconds && configManager.clock_seconds_bar) {
        updateSecondsBar(now, nowMs);
    }
    if (now == s_lastSecond) {
        return;
    }
    s_lastSecond = now;

    struct tm lt {};
    localtime_r(&now, &lt);
    const uint16_t fg = pageColor(s_page, lt.tm_sec, now);
    switch (s_page) {
        case ClockPage::Clock:
            drawClockPage(lt, fg);
            break;
        case ClockPage::Date:
            drawDatePage(lt, fg);
            break;
        case ClockPage::Countdown:
            drawCountdownPage(st, fg);
            break;
    }
    s_renderedMask |= static_cast<uint8_t>(1U << static_cast<uint8_t>(s_page));
}

// NOLINTEND(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-function-cognitive-complexity)
