// SPDX-License-Identifier: GPL-3.0-or-later
// GruClock host unit tests for include/clock/TimeMath.h (+ libc TZ handling used on the device).
// Build/run: tools/run_host_tests.sh  (compiled with zig for linux-musl, executed in WSL)

#include "clock/TimeMath.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

using namespace timemath;

static int g_fail = 0;
static int g_pass = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (cond) {                                                              \
            ++g_pass;                                                            \
        } else {                                                                 \
            ++g_fail;                                                            \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                        \
    } while (0)

#define CHECK_EQ(a, b)                                                                              \
    do {                                                                                            \
        long long _a = (long long)(a), _b = (long long)(b);                                         \
        if (_a == _b) {                                                                             \
            ++g_pass;                                                                               \
        } else {                                                                                    \
            ++g_fail;                                                                               \
            std::printf("FAIL %s:%d  %s == %s  (%lld != %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b); \
        }                                                                                           \
    } while (0)

static void testCivil() {
    CHECK_EQ(daysFromCivil(1970, 1, 1), 0);
    CHECK_EQ(daysFromCivil(2000, 3, 1), 11017);
    CHECK_EQ(daysFromCivil(2026, 11, 23), 20780);  // = 1795467235 / 86400
    // round trip over ~230 years, every day
    for (int64_t d = daysFromCivil(1990, 1, 1); d <= daysFromCivil(2220, 12, 31); ++d) {
        int y, m, dd;
        civilFromDays(d, y, m, dd);
        if (daysFromCivil(y, m, dd) != d) {
            CHECK(false);
            break;
        }
    }
    int y, m, d;
    civilFromDays(daysFromCivil(2028, 2, 29), y, m, d);
    CHECK(y == 2028 && m == 2 && d == 29);
    // weekdays: 1970-01-01 Thursday, 2026-11-23 Monday, 2000-01-01 Saturday, 2027-03-15 Monday
    CHECK_EQ(weekdayFromDays(0), 4);
    CHECK_EQ(weekdayFromDays(daysFromCivil(2026, 11, 23)), 1);
    CHECK_EQ(weekdayFromDays(daysFromCivil(2000, 1, 1)), 6);
    CHECK_EQ(weekdayFromDays(daysFromCivil(2027, 3, 15)), 1);
    CHECK_EQ(weekdayFromDays(daysFromCivil(1969, 12, 31)), 3);  // negative days
}

static void testValidation() {
    CHECK(isLeapYear(2000));
    CHECK(!isLeapYear(2100));
    CHECK(isLeapYear(2028));
    CHECK(!isLeapYear(2027));
    CHECK_EQ(daysInMonth(2027, 2), 28);
    CHECK_EQ(daysInMonth(2028, 2), 29);
    CHECK_EQ(daysInMonth(2027, 13), 0);
    CHECK(isValidDate(2028, 2, 29));
    CHECK(!isValidDate(2027, 2, 29));
    CHECK(!isValidDate(2027, 4, 31));
    CHECK(!isValidDate(1999, 1, 1));
    CHECK(!isValidDate(2200, 1, 1));
}

static int64_t brute(int64_t from, int64_t to) {
    int64_t n = 0;
    for (int64_t d = from + 1; d <= to; ++d) {
        int wd = weekdayFromDays(d);
        if (wd != 0 && wd != 6) ++n;
    }
    return n;
}

static void testWorkdays() {
    const int64_t mon = daysFromCivil(2026, 11, 23);  // Monday
    CHECK_EQ(countWorkdays(mon, mon), 0);
    CHECK_EQ(countWorkdays(mon, mon - 5), 0);
    CHECK_EQ(countWorkdays(mon, mon + 1), 1);   // Tue
    CHECK_EQ(countWorkdays(mon, mon + 4), 4);   // Tue..Fri
    CHECK_EQ(countWorkdays(mon, mon + 6), 4);   // + Sat, Sun
    CHECK_EQ(countWorkdays(mon, mon + 7), 5);   // + next Mon
    const int64_t fri = daysFromCivil(2026, 11, 27);
    CHECK_EQ(countWorkdays(fri, fri + 2), 0);   // Sat, Sun
    CHECK_EQ(countWorkdays(fri, fri + 3), 1);   // Mon
    // exhaustive against brute force: every start weekday, ranges 0..800 days
    bool ok = true;
    for (int64_t s = mon; s < mon + 7 && ok; ++s) {
        for (int64_t len = 0; len <= 800; ++len) {
            if (countWorkdays(s, s + len) != brute(s, s + len)) {
                ok = false;
                std::printf("  mismatch start=%lld len=%lld\n", (long long)s, (long long)len);
                break;
            }
        }
    }
    CHECK(ok);
}

static void testParse() {
    LocalDateTime dt;
    CHECK(parseLocalDateTime("2027-03-15T08:00", dt));
    CHECK(dt.year == 2027 && dt.month == 3 && dt.day == 15 && dt.hour == 8 && dt.minute == 0);
    CHECK(parseLocalDateTime("2027-03-15 23:59", dt));
    CHECK(dt.hour == 23 && dt.minute == 59);
    CHECK(parseLocalDateTime("2028-02-29T00:00:30", dt));
    CHECK(!parseLocalDateTime("2027-02-29T00:00", dt));
    CHECK(!parseLocalDateTime("2027-03-15T24:00", dt));
    CHECK(!parseLocalDateTime("2027-03-15T08:60", dt));
    CHECK(!parseLocalDateTime("2027-3-15T08:00", dt));
    CHECK(!parseLocalDateTime("2027-03-15T08:00Z", dt));
    CHECK(!parseLocalDateTime("2027-03-15T08:00:61", dt));
    CHECK(!parseLocalDateTime("", dt));
    CHECK(!parseLocalDateTime(nullptr, dt));
    CHECK(!parseLocalDateTime("abcd-ef-ghTij:kl", dt));
    CHECK(!parseLocalDateTime("1999-12-31T10:00", dt));
}

static void testCountdown() {
    const int64_t now = 1795467235;  // 2026-11-23 20:53:55 UTC
    Countdown c = computeCountdown(now, now - 1, 0, 0);
    CHECK(c.reached);
    CHECK_EQ(c.totalSeconds, 0);
    c = computeCountdown(now, now, 0, 0);
    CHECK(c.reached);
    c = computeCountdown(now, now + 1, 10, 10);
    CHECK(!c.reached);
    CHECK_EQ(c.totalSeconds, 1);
    CHECK_EQ(c.days, 0);
    CHECK_EQ(c.hours, 0);
    CHECK_EQ(c.minutes, 0);
    CHECK_EQ(c.workdays, 0);
    const int64_t rem = 3 * 86400 + 5 * 3600 + 7 * 60 + 9;
    c = computeCountdown(now, now + rem, daysFromCivil(2026, 11, 23), daysFromCivil(2026, 11, 26));
    CHECK_EQ(c.days, 3);
    CHECK_EQ(c.hours, 77);
    CHECK_EQ(c.minutes, 77 * 60 + 7);
    CHECK_EQ(c.workdays, 3);  // Tue, Wed, Thu

    char buf[32];
    formatHms(rem, buf, sizeof buf);
    CHECK(std::strcmp(buf, "77:07:09") == 0);
    formatHms(0, buf, sizeof buf);
    CHECK(std::strcmp(buf, "0:00:00") == 0);
    formatHms(-5, buf, sizeof buf);
    CHECK(std::strcmp(buf, "0:00:00") == 0);
    formatHms(36000000, buf, sizeof buf);
    CHECK(std::strcmp(buf, "10000:00:00") == 0);
    char small[5];
    formatHms(rem, small, sizeof small);  // truncation must stay NUL terminated
    CHECK(std::strlen(small) == 4);
}

static void testNames() {
    CHECK(std::strcmp(weekdayNameDe(0), "Sonntag") == 0);
    CHECK(std::strcmp(weekdayNameDe(4), "Donnerstag") == 0);
    CHECK(std::strcmp(weekdayNameDe(7), "?") == 0);
    CHECK(std::strcmp(monthNameDe(3), "M\x84rz") == 0);
    CHECK(std::strcmp(monthNameDe(12), "Dezember") == 0);
    CHECK(std::strcmp(monthNameDe(0), "?") == 0);
    // every name must fit the display: <= 13 chars at text size 3 (18 px each, 240 px)
    for (int i = 0; i < 7; ++i) CHECK(std::strlen(weekdayNameDe(i)) <= 13);
    for (int i = 1; i <= 12; ++i) CHECK(std::strlen(monthNameDe(i)) <= 13);
}

static void testUtf8() {
    char out[64];
    utf8ToCp437("Neue Lage", out, sizeof out);
    CHECK(std::strcmp(out, "Neue Lage") == 0);
    utf8ToCp437("\xC3\xA4\xC3\xB6\xC3\xBC\xC3\x84\xC3\x96\xC3\x9C\xC3\x9F", out, sizeof out);  // äöüÄÖÜß
    CHECK(std::strcmp(out, "\x84\x94\x81\x8E\x99\x9A\xE1") == 0);
    utf8ToCp437("A\xF0\x9F\x8E\x89" "B", out, sizeof out);  // emoji -> single '?'
    CHECK(std::strcmp(out, "A?B") == 0);
    utf8ToCp437("x\xC3", out, sizeof out);  // truncated sequence at end
    CHECK(std::strlen(out) == 2);
    utf8ToCp437("abcdef", out, 4);
    CHECK(std::strcmp(out, "abc") == 0);
    utf8ToCp437(nullptr, out, sizeof out);
    CHECK(out[0] == '\0');
    utf8ToCp437("tab\there", out, sizeof out);
    CHECK(std::strcmp(out, "tab?here") == 0);
}

// The device converts the countdown target (local time) with mktime() under the POSIX TZ string.
// musl and newlib both implement POSIX TZ rules; this checks the Vienna DST edges.
static int64_t localToEpoch(int y, int mo, int d, int h, int mi) {
    struct tm t {};
    t.tm_year = y - 1900;
    t.tm_mon = mo - 1;
    t.tm_mday = d;
    t.tm_hour = h;
    t.tm_min = mi;
    t.tm_isdst = -1;
    return (int64_t)mktime(&t);
}

static void testVienna() {
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    // winter: UTC+1
    CHECK_EQ(localToEpoch(2027, 1, 15, 12, 0), 1800010800);       // 2027-01-15 11:00 UTC
    // summer: UTC+2
    CHECK_EQ(localToEpoch(2027, 7, 15, 12, 0), 1815645600);       // 2027-07-15 10:00 UTC (tzdata)
    // DST start 2027-03-28 02:00 -> 03:00: 01:59 local = 00:59 UTC, 03:00 local = 01:00 UTC
    CHECK_EQ(localToEpoch(2027, 3, 28, 3, 0) - localToEpoch(2027, 3, 28, 1, 59), 60);
    // DST end 2027-10-31 03:00 -> 02:00
    CHECK_EQ(localToEpoch(2027, 10, 31, 4, 0) - localToEpoch(2027, 10, 31, 1, 0), 4 * 3600);
    time_t e = 1795467235;  // 2026-11-23 20:53:55 UTC -> 21:53:55 CET
    struct tm lt {};
    localtime_r(&e, &lt);
    CHECK(lt.tm_hour == 21 && lt.tm_min == 53 && lt.tm_wday == 1);
    // full countdown through a DST change: Sat 2027-03-27 12:00 -> Mon 2027-03-29 12:00 = 47 h
    int64_t a = localToEpoch(2027, 3, 27, 12, 0), b = localToEpoch(2027, 3, 29, 12, 0);
    Countdown c = computeCountdown(a, b, daysFromCivil(2027, 3, 27), daysFromCivil(2027, 3, 29));
    CHECK_EQ(c.hours, 47);
    CHECK_EQ(c.days, 1);
    CHECK_EQ(c.workdays, 1);
}

static void testPageSlots() {
    const uint16_t d[3] = {20, 10, 5};  // cycle 35 s
    PageSlot s = pageSlotAt(0, d, 3, 0x7);
    CHECK_EQ(s.page, 0);
    CHECK_EQ(s.start, 0);
    CHECK_EQ(s.end, 20);
    CHECK_EQ(pageSlotAt(19, d, 3, 0x7).page, 0);
    CHECK_EQ(pageSlotAt(20, d, 3, 0x7).page, 1);
    CHECK_EQ(pageSlotAt(29, d, 3, 0x7).page, 1);
    CHECK_EQ(pageSlotAt(30, d, 3, 0x7).page, 2);
    CHECK_EQ(pageSlotAt(34, d, 3, 0x7).page, 2);
    CHECK_EQ(pageSlotAt(35, d, 3, 0x7).page, 0);
    // 12:00:07 = 43207 s = 1234 cycles (43190) + 17 s -> page 0, slot 43190..43210
    s = pageSlotAt(43207, d, 3, 0x7);
    CHECK_EQ(s.page, 0);
    CHECK_EQ(s.start, 43190);
    CHECK_EQ(s.end, 43210);
    // 86400 = 2468 * 35 + 20: the last cycle of the day only shows page 0 and ends at midnight
    s = pageSlotAt(86399, d, 3, 0x7);
    CHECK_EQ(s.page, 0);
    CHECK_EQ(s.start, 86380);
    CHECK_EQ(s.end, 86400);
    // disabled pages are left out of the cycle (Clock 20 + Countdown 5 = 25 s)
    CHECK_EQ(pageSlotAt(24, d, 3, 0x5).page, 2);
    CHECK_EQ(pageSlotAt(25, d, 3, 0x5).page, 0);
    CHECK_EQ(pageSlotAt(20, d, 3, 0x5).start, 20);
    // a single page: a new slot every duration
    s = pageSlotAt(25, d, 3, 0x2);
    CHECK_EQ(s.page, 1);
    CHECK_EQ(s.start, 20);
    // nothing enabled / out of range
    CHECK_EQ(pageSlotAt(10, d, 3, 0).page, -1);
    CHECK_EQ(pageSlotAt(-1, d, 3, 0x7).page, -1);
    CHECK_EQ(pageSlotAt(86400, d, 3, 0x7).page, -1);
}

int main() {
    testCivil();
    testValidation();
    testWorkdays();
    testParse();
    testCountdown();
    testNames();
    testUtf8();
    testVienna();
    testPageSlots();
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
