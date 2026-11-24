// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - color helpers for the display pages (pure C++, unit tested on the host).
 */

#ifndef GRUCLOCK_COLOR_MATH_H
#define GRUCLOCK_COLOR_MATH_H

#include <cstddef>
#include <cstdint>

namespace colormath {

enum class ColorMode : uint8_t {
    Fixed = 0,    // one configurable color
    Seconds = 1,  // hue follows the seconds of the current minute: 0 s red ... 59 s magenta (full circle per minute)
    Rotate = 2,   // hue rotates continuously, one full circle per `rotateSeconds`
};

static constexpr uint32_t DEFAULT_COLOR = 0xFFFFFF;  // white
static constexpr uint16_t DEFAULT_ROTATE_SECONDS = 60;
static constexpr uint16_t MIN_ROTATE_SECONDS = 2;
static constexpr uint16_t MAX_ROTATE_SECONDS = 3600;

auto rgb888To565(uint32_t rgb) -> uint16_t;
auto rgb565To888(uint16_t c) -> uint32_t;  // approximate inverse (low bits replicated)
auto hsvToRgb565(uint16_t hue) -> uint16_t;  // full saturation / value, hue 0..359 (wraps)

// Color of an element for the given mode. `second` = 0..59 of the current local time, `epoch` = unix seconds.
auto colorFor(ColorMode mode, uint32_t fixedRgb, int second, int64_t epoch, uint16_t rotateSeconds) -> uint16_t;

// "#RRGGBB" or "RRGGBB" (case-insensitive) -> 0xRRGGBB
auto parseHexColor(const char* text, uint32_t& out) -> bool;
// 0xRRGGBB -> "#RRGGBB" (buf >= 8)
void formatHexColor(uint32_t rgb, char* buf, size_t len);

}  // namespace colormath

#endif  // GRUCLOCK_COLOR_MATH_H
