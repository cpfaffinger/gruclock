// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - pure time/date/countdown helpers (see include/clock/TimeMath.h).
 */

// GruClock: display layout coordinates, bit masks, RGB565 values and ArduinoJson key access are clearer
// inline; these style-only rules are disabled for this file. All bugprone-* checks stay active.
// NOLINTBEGIN(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-misplaced-array-index,modernize-use-auto,readability-function-cognitive-complexity,modernize-raw-string-literal)

#include "clock/TimeMath.h"

#include <cstdio>

namespace timemath {

static constexpr int MIN_YEAR = 2000;
static constexpr int MAX_YEAR = 2199;
static constexpr int64_t DAYS_PER_ERA = 146097;
static constexpr int64_t YEARS_PER_ERA = 400;
static constexpr int64_t EPOCH_SHIFT = 719468;  // days from 0000-03-01 to 1970-01-01
static constexpr int DAYS_PER_WEEK = 7;
static constexpr int WORKDAYS_PER_WEEK = 5;
static constexpr int THURSDAY = 4;  // 1970-01-01 was a Thursday
static constexpr int SATURDAY = 6;
static constexpr int SUNDAY = 0;

auto daysFromCivil(int year, int month, int day) -> int64_t {
    const int64_t yAdj = static_cast<int64_t>(year) - (month <= 2 ? 1 : 0);
    const int64_t era = (yAdj >= 0 ? yAdj : yAdj - (YEARS_PER_ERA - 1)) / YEARS_PER_ERA;
    const auto yoe = static_cast<int64_t>(yAdj - era * YEARS_PER_ERA);                 // [0, 399]
    const int64_t monthIdx = month > 2 ? month - 3 : month + 9;                          // [0, 11]
    const int64_t doy = (153 * monthIdx + 2) / 5 + day - 1;                              // [0, 365]
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;                           // [0, 146096]
    return era * DAYS_PER_ERA + doe - EPOCH_SHIFT;
}

void civilFromDays(int64_t days, int& year, int& month, int& day) {
    const int64_t shifted = days + EPOCH_SHIFT;
    const int64_t era = (shifted >= 0 ? shifted : shifted - (DAYS_PER_ERA - 1)) / DAYS_PER_ERA;
    const int64_t doe = shifted - era * DAYS_PER_ERA;                                    // [0, 146096]
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;          // [0, 399]
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);                         // [0, 365]
    const int64_t mp = (5 * doy + 2) / 153;                                              // [0, 11]
    day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    year = static_cast<int>(yoe + era * YEARS_PER_ERA + (month <= 2 ? 1 : 0));
}

auto weekdayFromDays(int64_t days) -> int {
    const int64_t wd = (days % DAYS_PER_WEEK + DAYS_PER_WEEK + THURSDAY) % DAYS_PER_WEEK;
    return static_cast<int>(wd);
}

auto isLeapYear(int year) -> bool { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

auto daysInMonth(int year, int month) -> int {
    static constexpr int DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2 && isLeapYear(year)) {
        return 29;
    }
    return DAYS[month - 1];
}

auto isValidDate(int year, int month, int day) -> bool {
    return year >= MIN_YEAR && year <= MAX_YEAR && month >= 1 && month <= 12 && day >= 1 &&
           day <= daysInMonth(year, month);
}

auto countWorkdays(int64_t fromDayExclusive, int64_t toDayInclusive) -> int64_t {
    if (toDayInclusive <= fromDayExclusive) {
        return 0;
    }
    const int64_t total = toDayInclusive - fromDayExclusive;  // number of days in the range
    const int64_t fullWeeks = total / DAYS_PER_WEEK;
    int64_t count = fullWeeks * WORKDAYS_PER_WEEK;
    const int64_t rest = total % DAYS_PER_WEEK;
    int64_t day = fromDayExclusive + fullWeeks * DAYS_PER_WEEK;
    for (int64_t i = 0; i < rest; ++i) {
        ++day;
        const int wd = weekdayFromDays(day);
        if (wd != SATURDAY && wd != SUNDAY) {
            ++count;
        }
    }
    return count;
}

static auto readDigits(const char*& p, int count, int& out) -> bool {
    int value = 0;
    for (int i = 0; i < count; ++i) {
        if (p[i] < '0' || p[i] > '9') {
            return false;
        }
        value = value * 10 + (p[i] - '0');
    }
    p += count;
    out = value;
    return true;
}

auto parseLocalDateTime(const char* text, LocalDateTime& out) -> bool {
    if (text == nullptr) {
        return false;
    }
    const char* p = text;
    LocalDateTime dt;
    if (!readDigits(p, 4, dt.year) || *p++ != '-' || !readDigits(p, 2, dt.month) || *p++ != '-' ||
        !readDigits(p, 2, dt.day)) {
        return false;
    }
    if (*p != 'T' && *p != ' ') {
        return false;
    }
    ++p;
    if (!readDigits(p, 2, dt.hour) || *p++ != ':' || !readDigits(p, 2, dt.minute)) {
        return false;
    }
    if (*p == ':') {  // optional seconds, ignored
        ++p;
        int seconds = 0;
        if (!readDigits(p, 2, seconds) || seconds > 59) {
            return false;
        }
    }
    if (*p != '\0') {
        return false;
    }
    if (!isValidDate(dt.year, dt.month, dt.day) || dt.hour > 23 || dt.minute > 59) {
        return false;
    }
    out = dt;
    return true;
}

auto computeCountdown(int64_t nowEpoch, int64_t targetEpoch, int64_t nowDay, int64_t targetDay) -> Countdown {
    Countdown c;
    const int64_t remaining = targetEpoch - nowEpoch;
    if (remaining <= 0) {
        c.reached = true;
        return c;
    }
    c.totalSeconds = remaining;
    c.days = remaining / SECONDS_PER_DAY;
    c.hours = remaining / SECONDS_PER_HOUR;
    c.minutes = remaining / SECONDS_PER_MINUTE;
    c.workdays = countWorkdays(nowDay, targetDay);
    return c;
}

void formatHms(int64_t totalSeconds, char* buf, size_t len) {
    if (buf == nullptr || len == 0) {
        return;
    }
    if (totalSeconds < 0) {
        totalSeconds = 0;
    }
    const long long h = static_cast<long long>(totalSeconds / SECONDS_PER_HOUR);
    const int m = static_cast<int>((totalSeconds % SECONDS_PER_HOUR) / SECONDS_PER_MINUTE);
    const int s = static_cast<int>(totalSeconds % SECONDS_PER_MINUTE);
    snprintf(buf, len, "%lld:%02d:%02d", h, m, s);
}

auto weekdayNameDe(int weekday) -> const char* {
    static const char* const NAMES[7] = {"Sonntag", "Montag", "Dienstag", "Mittwoch",
                                         "Donnerstag", "Freitag", "Samstag"};
    if (weekday < 0 || weekday > 6) {
        return "?";
    }
    return NAMES[weekday];
}

auto monthNameDe(int month) -> const char* {
    static const char* const NAMES[12] = {"Januar", "Februar", "M\x84rz",   "April",   "Mai",      "Juni",
                                          "Juli",   "August",  "September", "Oktober", "November", "Dezember"};
    if (month < 1 || month > 12) {
        return "?";
    }
    return NAMES[month - 1];
}

void utf8ToCp437(const char* in, char* out, size_t len) {
    if (out == nullptr || len == 0) {
        return;
    }
    size_t o = 0;
    const auto* p = reinterpret_cast<const unsigned char*>(in != nullptr ? in : "");
    while (*p != 0 && o + 1 < len) {
        unsigned char c = *p;
        if (c < 0x80) {
            out[o++] = (c >= 0x20 && c != 0x7F) ? static_cast<char>(c) : '?';
            ++p;
            continue;
        }
        if (c == 0xC3 && p[1] != 0) {  // U+00C0..U+00FF
            char mapped = '?';
            switch (p[1]) {
                case 0xA4: mapped = '\x84'; break;  // ae
                case 0xB6: mapped = '\x94'; break;  // oe
                case 0xBC: mapped = '\x81'; break;  // ue
                case 0x84: mapped = '\x8E'; break;  // AE
                case 0x96: mapped = '\x99'; break;  // OE
                case 0x9C: mapped = '\x9A'; break;  // UE
                case 0x9F: mapped = '\xE1'; break;  // sharp s
                default: break;
            }
            out[o++] = mapped;
            p += 2;
            continue;
        }
        // Skip any other multi-byte sequence (lead byte + continuation bytes) as one '?'
        out[o++] = '?';
        ++p;
        while ((*p & 0xC0) == 0x80) {
            ++p;
        }
    }
    out[o] = '\0';
}

auto pageSlotAt(int32_t secondOfDay, const uint16_t* durations, uint8_t count, uint8_t enabledMask) -> PageSlot {
    PageSlot slot;
    constexpr auto DAY = static_cast<int32_t>(SECONDS_PER_DAY);
    if (durations == nullptr || secondOfDay < 0 || secondOfDay >= DAY) {
        return slot;
    }
    int32_t cycle = 0;
    for (uint8_t i = 0; i < count && i < 8; ++i) {
        if (((enabledMask >> i) & 1U) != 0) {
            cycle += durations[i];
        }
    }
    if (cycle <= 0) {
        return slot;
    }
    int32_t t = secondOfDay - secondOfDay % cycle;  // start of the current cycle
    for (uint8_t i = 0; i < count && i < 8; ++i) {
        if (((enabledMask >> i) & 1U) == 0 || durations[i] == 0) {
            continue;
        }
        const int32_t end = t + durations[i];
        if (secondOfDay < end) {
            slot.page = i;
            slot.start = t;
            slot.end = end < DAY ? end : DAY;
            return slot;
        }
        t = end;
    }
    return slot;  // not reached: the cycle covers secondOfDay
}

}  // namespace timemath

// NOLINTEND(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-misplaced-array-index,modernize-use-auto,readability-function-cognitive-complexity,modernize-raw-string-literal)
