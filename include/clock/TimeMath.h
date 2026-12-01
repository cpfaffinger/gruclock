// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - pure time/date/countdown helpers.
 *
 * No Arduino dependencies on purpose: this file is compiled into the firmware AND into the host unit
 * tests in test/host (run with tools/run_host_tests.sh).
 */

#ifndef GRUCLOCK_TIME_MATH_H
#define GRUCLOCK_TIME_MATH_H

#include <cstddef>
#include <cstdint>

namespace timemath {

static constexpr int64_t SECONDS_PER_MINUTE = 60;
static constexpr int64_t SECONDS_PER_HOUR = 3600;
static constexpr int64_t SECONDS_PER_DAY = 86400;

// Any epoch below this is treated as "clock not set yet" (2023-11-14).
static constexpr int64_t MIN_VALID_EPOCH = 1700000000;

struct LocalDateTime {
    int year = 0;
    int month = 0;  // 1..12
    int day = 0;    // 1..31
    int hour = 0;   // 0..23
    int minute = 0; // 0..59
};

struct Countdown {
    bool reached = false;       // target time is now or in the past
    int64_t totalSeconds = 0;   // remaining seconds (0 when reached)
    int64_t days = 0;           // full 24h periods remaining
    int64_t workdays = 0;       // Mon-Fri calendar days after today up to and including the target day
    int64_t hours = 0;          // full hours remaining
    int64_t minutes = 0;        // full minutes remaining
};

// Proleptic Gregorian calendar <-> days since 1970-01-01 (H. Hinnant's algorithms).
auto daysFromCivil(int year, int month, int day) -> int64_t;
void civilFromDays(int64_t days, int& year, int& month, int& day);

// 0 = Sunday ... 6 = Saturday
auto weekdayFromDays(int64_t days) -> int;

auto isLeapYear(int year) -> bool;
auto daysInMonth(int year, int month) -> int;
auto isValidDate(int year, int month, int day) -> bool;

// Number of Mon-Fri days d with fromDayExclusive < d <= toDayInclusive (0 if the range is empty).
auto countWorkdays(int64_t fromDayExclusive, int64_t toDayInclusive) -> int64_t;

// Parses "YYYY-MM-DDTHH:MM" (also accepts a space instead of 'T' and an optional ":SS" which is ignored).
// Validates the calendar date and the time ranges. Years 2000..2199.
auto parseLocalDateTime(const char* text, LocalDateTime& out) -> bool;

// nowDay / targetDay are LOCAL calendar days (daysFromCivil of the local dates).
auto computeCountdown(int64_t nowEpoch, int64_t targetEpoch, int64_t nowDay, int64_t targetDay) -> Countdown;

// Formats seconds as "H:MM:SS" with unlimited hours (e.g. "2952:05:09"). Negative -> "0:00:00".
void formatHms(int64_t totalSeconds, char* buf, size_t len);

// German names. Strings are CP437 encoded (for the display font), e.g. "M\x84rz".
auto weekdayNameDe(int weekday) -> const char*;  // 0 = Sonntag
auto monthNameDe(int month) -> const char*;      // 1 = Januar

// Converts UTF-8 to CP437 for the built-in display font. German umlauts and sharp s are mapped,
// other non-ASCII characters become '?'. Always NUL-terminates when len > 0.
void utf8ToCp437(const char* in, char* out, size_t len);

// Page rotation tied to the wall clock, so clocks with the same page settings switch at the same moment no
// matter when they booted. The enabled pages (bit i of enabledMask = page i, in page order) are shown one
// after another, each for its duration in seconds; the cycle starts again at every local midnight
// (0:00:00). If the cycle does not fit evenly into a day, the last slot before midnight is shorter.
struct PageSlot {
    int page = -1;      // -1: no page enabled / no duration
    int32_t start = 0;  // second of the day the slot started (0..86399)
    int32_t end = 0;    // second of the day the slot ends (exclusive, at most 86400)
};
auto pageSlotAt(int32_t secondOfDay, const uint16_t* durations, uint8_t count, uint8_t enabledMask) -> PageSlot;

}  // namespace timemath

#endif  // GRUCLOCK_TIME_MATH_H
