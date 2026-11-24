// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - color helpers (see include/clock/ColorMath.h).
 */

// GruClock: RGB565 bit layouts and hue math are clearer with inline numbers; style-only rules off for this
// file. All bugprone-* checks stay active.
// NOLINTBEGIN(readability-magic-numbers,readability-identifier-length)

#include "clock/ColorMath.h"

#include <cstdio>

namespace colormath {

auto rgb888To565(uint32_t rgb) -> uint16_t {
    const uint32_t r = (rgb >> 16) & 0xFF;
    const uint32_t g = (rgb >> 8) & 0xFF;
    const uint32_t b = rgb & 0xFF;
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

auto rgb565To888(uint16_t c) -> uint32_t {
    const uint32_t r5 = (c >> 11) & 0x1F;
    const uint32_t g6 = (c >> 5) & 0x3F;
    const uint32_t b5 = c & 0x1F;
    const uint32_t r = (r5 << 3) | (r5 >> 2);
    const uint32_t g = (g6 << 2) | (g6 >> 4);
    const uint32_t b = (b5 << 3) | (b5 >> 2);
    return (r << 16) | (g << 8) | b;
}

auto hsvToRgb565(uint16_t hue) -> uint16_t {
    hue = static_cast<uint16_t>(hue % 360);
    const uint16_t region = hue / 60;
    const auto rem = static_cast<uint8_t>((hue % 60) * 255 / 60);
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    switch (region) {
        case 0: r = 255; g = rem; break;
        case 1: r = static_cast<uint8_t>(255 - rem); g = 255; break;
        case 2: g = 255; b = rem; break;
        case 3: g = static_cast<uint8_t>(255 - rem); b = 255; break;
        case 4: r = rem; b = 255; break;
        default: r = 255; b = static_cast<uint8_t>(255 - rem); break;
    }
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

auto colorFor(ColorMode mode, uint32_t fixedRgb, int second, int64_t epoch, uint16_t rotateSeconds) -> uint16_t {
    switch (mode) {
        case ColorMode::Seconds: {
            const int s = second < 0 ? 0 : (second > 59 ? 59 : second);
            return hsvToRgb565(static_cast<uint16_t>(s * 6));
        }
        case ColorMode::Rotate: {
            const uint16_t period = rotateSeconds < MIN_ROTATE_SECONDS ? MIN_ROTATE_SECONDS : rotateSeconds;
            int64_t pos = epoch % period;
            if (pos < 0) {
                pos += period;
            }
            return hsvToRgb565(static_cast<uint16_t>(pos * 360 / period));
        }
        case ColorMode::Fixed:
        default:
            return rgb888To565(fixedRgb);
    }
}

static auto hexValue(char c) -> int {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

auto parseHexColor(const char* text, uint32_t& out) -> bool {
    if (text == nullptr) {
        return false;
    }
    const char* p = text[0] == '#' ? text + 1 : text;
    uint32_t value = 0;
    for (int i = 0; i < 6; ++i) {
        const int v = hexValue(p[i]);
        if (v < 0) {
            return false;
        }
        value = (value << 4) | static_cast<uint32_t>(v);
    }
    if (p[6] != '\0') {
        return false;
    }
    out = value;
    return true;
}

void formatHexColor(uint32_t rgb, char* buf, size_t len) {
    if (buf == nullptr || len == 0) {
        return;
    }
    snprintf(buf, len, "#%06X", static_cast<unsigned>(rgb & 0xFFFFFF));
}

}  // namespace colormath

// NOLINTEND(readability-magic-numbers,readability-identifier-length)
