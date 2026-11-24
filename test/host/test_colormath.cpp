// SPDX-License-Identifier: GPL-3.0-or-later
// GruClock host tests for include/clock/ColorMath.h

#include "clock/ColorMath.h"

#include <cstdio>
#include <cstring>

using namespace colormath;

static int g_fail = 0;
static int g_pass = 0;

#define CHECK_EQ(a, b)                                                                                  \
    do {                                                                                                \
        long long _a = (long long)(a), _b = (long long)(b);                                             \
        if (_a == _b) {                                                                                 \
            ++g_pass;                                                                                   \
        } else {                                                                                        \
            ++g_fail;                                                                                   \
            std::printf("FAIL %s:%d  %s == %s  (0x%llx != 0x%llx)\n", __FILE__, __LINE__, #a, #b, _a, _b); \
        }                                                                                               \
    } while (0)
#define CHECK(c) CHECK_EQ(!!(c), 1)

int main() {
    // RGB565 conversion
    CHECK_EQ(rgb888To565(0xFFFFFF), 0xFFFF);
    CHECK_EQ(rgb888To565(0x000000), 0x0000);
    CHECK_EQ(rgb888To565(0xFF0000), 0xF800);
    CHECK_EQ(rgb888To565(0x00FF00), 0x07E0);
    CHECK_EQ(rgb888To565(0x0000FF), 0x001F);
    CHECK_EQ(rgb565To888(0xFFFF), 0xFFFFFF);
    CHECK_EQ(rgb565To888(0xF800), 0xFF0000);
    // round trip 565 -> 888 -> 565 is exact for all values
    bool rt = true;
    for (uint32_t c = 0; c <= 0xFFFF; ++c) {
        if (rgb888To565(rgb565To888(static_cast<uint16_t>(c))) != c) {
            rt = false;
            break;
        }
    }
    CHECK(rt);

    // HSV wheel corners
    CHECK_EQ(hsvToRgb565(0), 0xF800);    // red
    CHECK_EQ(hsvToRgb565(120), 0x07E0);  // green
    CHECK_EQ(hsvToRgb565(240), 0x001F);  // blue
    CHECK_EQ(hsvToRgb565(360), 0xF800);  // wraps
    CHECK_EQ(hsvToRgb565(720 + 120), 0x07E0);
    // never black (full saturation/value) anywhere on the wheel
    bool neverBlack = true;
    for (int h = 0; h < 360; ++h) {
        if (hsvToRgb565(static_cast<uint16_t>(h)) == 0) neverBlack = false;
    }
    CHECK(neverBlack);

    // modes
    CHECK_EQ(colorFor(ColorMode::Fixed, 0x00FF00, 30, 0, 60), 0x07E0);
    CHECK_EQ(colorFor(ColorMode::Seconds, 0, 0, 0, 60), hsvToRgb565(0));
    CHECK_EQ(colorFor(ColorMode::Seconds, 0, 20, 0, 60), hsvToRgb565(120));
    CHECK_EQ(colorFor(ColorMode::Seconds, 0, 59, 0, 60), hsvToRgb565(354));
    CHECK_EQ(colorFor(ColorMode::Seconds, 0, 99, 0, 60), hsvToRgb565(354));  // clamped
    CHECK_EQ(colorFor(ColorMode::Seconds, 0, -3, 0, 60), hsvToRgb565(0));
    CHECK_EQ(colorFor(ColorMode::Rotate, 0, 0, 0, 60), hsvToRgb565(0));
    CHECK_EQ(colorFor(ColorMode::Rotate, 0, 0, 15, 60), hsvToRgb565(90));
    CHECK_EQ(colorFor(ColorMode::Rotate, 0, 0, 1795467235, 60), hsvToRgb565((1795467235 % 60) * 6));
    CHECK_EQ(colorFor(ColorMode::Rotate, 0, 0, 5, 0), colorFor(ColorMode::Rotate, 0, 0, 5, MIN_ROTATE_SECONDS));
    CHECK_EQ(colorFor(ColorMode::Rotate, 0, 0, -1, 60), hsvToRgb565(354));
    CHECK_EQ(colorFor(static_cast<ColorMode>(9), 0xFF0000, 0, 0, 60), 0xF800);  // unknown -> fixed

    // hex parsing
    uint32_t v = 0;
    CHECK(parseHexColor("#FFA500", v));
    CHECK_EQ(v, 0xFFA500);
    CHECK(parseHexColor("00ff7f", v));
    CHECK_EQ(v, 0x00FF7F);
    CHECK(!parseHexColor("#FFA50", v));
    CHECK(!parseHexColor("#FFA5000", v));
    CHECK(!parseHexColor("#GGA500", v));
    CHECK(!parseHexColor("", v));
    CHECK(!parseHexColor(nullptr, v));
    char buf[8];
    formatHexColor(0xFFA500, buf, sizeof buf);
    CHECK(std::strcmp(buf, "#FFA500") == 0);
    formatHexColor(0x1000A, buf, sizeof buf);
    CHECK(std::strcmp(buf, "#01000A") == 0);

    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
