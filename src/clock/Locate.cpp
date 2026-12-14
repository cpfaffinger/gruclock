// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - locate screen, see include/clock/Locate.h
 *
 * Layout (240 x 240): a 6 px frame around the edge breathes between dark and bright blue (the "UID light"),
 * three sonar rings rise from a pulsing dot in the middle and fade towards the edge, "HIER BIN ICH" above,
 * device id and IP below. Only what moved is redrawn: the old ring is erased in black, the frame is filled
 * again only when its colour step changes. A frame costs ~10 ms of SPI time.
 */

// GruClock: layout coordinates and colour values are clearer inline. All bugprone-* checks stay active.
// NOLINTBEGIN(readability-magic-numbers,readability-identifier-length)

#include "clock/Locate.h"

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <Logger.h>
#include <array>

#include "callhome/CallHome.h"
#include "clock/ClockPages.h"
#include "display/DisplayManager.h"

namespace locate {
namespace {

constexpr const char* TAG = "Locate";
constexpr int16_t SCREEN = 240;
constexpr int16_t FRAME = 6;
constexpr int16_t CX = 120;
constexpr int16_t CY = 112;
constexpr int16_t RING_MIN = 16;
constexpr int16_t RING_MAX = 70;
constexpr int16_t DOT_MIN = 6;
constexpr int16_t DOT_MAX = 11;
constexpr size_t RINGS = 3;
constexpr uint32_t RING_PERIOD_MS = 1800;   // a ring needs this long from the dot to the edge
constexpr uint32_t BREATH_PERIOD_MS = 1600;  // frame: dark -> bright -> dark
constexpr uint32_t FRAME_MS = 40;
constexpr int BREATH_STEPS = 24;
constexpr uint32_t MS_PER_S = 1000;
constexpr int16_t CHAR_W = 6;

bool s_active = false;
Source s_source = Source::Local;
uint32_t s_startMs = 0;
uint32_t s_durationMs = 0;
uint32_t s_lastFrameMs = 0;
bool s_drawn = false;  // static parts (background, texts) are on screen
std::array<int16_t, RINGS> s_ringR{};
int16_t s_dotR = 0;
int s_breathStep = -1;

auto gfx() -> Arduino_GFX* { return DisplayManager::getGfx(); }

auto rgb(uint8_t r, uint8_t g, uint8_t b) -> uint16_t {
    return static_cast<uint16_t>(((r & 0xF8U) << 8U) | ((g & 0xFCU) << 3U) | (b >> 3U));
}

/** 0..1..0 over the period, eased (smoothstep) so the light lingers at both ends */
auto wave(uint32_t ms, uint32_t period) -> float {
    const float phase = static_cast<float>(ms % period) / static_cast<float>(period);
    const float tri = phase < 0.5F ? phase * 2.0F : (1.0F - phase) * 2.0F;
    return tri * tri * (3.0F - 2.0F * tri);
}

/** azure at full level, deep blue at the low end */
auto blue(float level) -> uint16_t {
    return rgb(static_cast<uint8_t>(10.0F * level), static_cast<uint8_t>(40.0F + 150.0F * level),
               static_cast<uint8_t>(90.0F + 165.0F * level));
}

void centeredText(int16_t y, uint8_t size, uint16_t color, const char* text) {
    Arduino_GFX* g = gfx();
    const auto width = static_cast<int16_t>(strlen(text) * CHAR_W * size);
    g->setTextWrap(false);
    g->setTextSize(size);
    g->setTextColor(color, LCD_BLACK);
    g->setCursor(static_cast<int16_t>((SCREEN - width) / 2), y);
    g->print(text);
}

void drawStatic() {
    gfx()->fillScreen(LCD_BLACK);
    centeredText(18, 2, LCD_WHITE, "HIER BIN ICH");
    centeredText(194, 2, blue(1.0F), callhome::deviceId());
    centeredText(216, 1, rgb(150, 150, 150), WiFi.localIP().toString().c_str());
    s_ringR.fill(0);
    s_dotR = 0;
    s_breathStep = -1;
    s_drawn = true;
}

void drawRing(int16_t r, uint16_t color) {
    gfx()->drawCircle(CX, CY, r, color);
    gfx()->drawCircle(CX, CY, static_cast<int16_t>(r + 1), color);
}

void drawFrame(uint32_t elapsed) {
    const int step = static_cast<int>(wave(elapsed, BREATH_PERIOD_MS) * BREATH_STEPS + 0.5F);
    if (step == s_breathStep) {
        return;
    }
    s_breathStep = step;
    const uint16_t c = blue(static_cast<float>(step) / BREATH_STEPS);
    Arduino_GFX* g = gfx();
    g->fillRect(0, 0, SCREEN, FRAME, c);
    g->fillRect(0, SCREEN - FRAME, SCREEN, FRAME, c);
    g->fillRect(0, FRAME, FRAME, SCREEN - 2 * FRAME, c);
    g->fillRect(SCREEN - FRAME, FRAME, FRAME, SCREEN - 2 * FRAME, c);
}

void drawSonar(uint32_t elapsed) {
    for (size_t i = 0; i < RINGS; ++i) {
        const uint32_t t = (elapsed + i * RING_PERIOD_MS / RINGS) % RING_PERIOD_MS;
        const float pos = static_cast<float>(t) / static_cast<float>(RING_PERIOD_MS);
        const auto r = static_cast<int16_t>(RING_MIN + pos * (RING_MAX - RING_MIN));
        if (r == s_ringR[i]) {
            continue;
        }
        if (s_ringR[i] > 0) {
            drawRing(s_ringR[i], LCD_BLACK);
        }
        s_ringR[i] = r;
        drawRing(r, blue(1.0F - pos * 0.9F));  // fades on its way out
    }
    // the dot beats with the breathing frame
    const auto dot = static_cast<int16_t>(DOT_MIN + wave(elapsed, BREATH_PERIOD_MS) * (DOT_MAX - DOT_MIN));
    if (dot != s_dotR) {
        if (dot < s_dotR) {
            gfx()->fillCircle(CX, CY, s_dotR, LCD_BLACK);
        }
        gfx()->fillCircle(CX, CY, dot, rgb(120, 220, 255));
        s_dotR = dot;
    }
}

}  // namespace

void start(uint32_t seconds, Source source) {
    if (seconds == 0) {
        stop();
        return;
    }
    seconds = seconds > MAX_SECONDS ? MAX_SECONDS : seconds;
    if (!s_active) {
        if (DisplayManager::isGifPlaying()) {
            DisplayManager::stopGif();
        }
        s_drawn = false;
        s_lastFrameMs = 0;
    }
    s_active = true;
    s_source = source;
    s_startMs = millis();
    s_durationMs = seconds * MS_PER_S;
    Logger::info((String("Locate on for ") + String(seconds) + " s (" +
                  (source == Source::Portal ? "portal" : "local") + ")")
                     .c_str(),
                 TAG);
}

void stop() {
    if (!s_active) {
        return;
    }
    s_active = false;
    s_drawn = false;
    gfx()->fillScreen(LCD_BLACK);
    ClockPages::requestFullRedraw();
    Logger::info("Locate off", TAG);
}

void loop() {
    if (!s_active) {
        return;
    }
    const uint32_t now = millis();
    const uint32_t elapsed = now - s_startMs;
    if (elapsed >= s_durationMs) {
        stop();
        return;
    }
    if (s_drawn && now - s_lastFrameMs < FRAME_MS) {
        return;
    }
    s_lastFrameMs = now;
    if (!s_drawn) {
        drawStatic();
    }
    drawFrame(elapsed);
    drawSonar(elapsed);
}

auto active() -> bool { return s_active; }

auto remainingSeconds() -> uint32_t {
    if (!s_active) {
        return 0;
    }
    const uint32_t elapsed = millis() - s_startMs;
    return elapsed >= s_durationMs ? 0 : (s_durationMs - elapsed + MS_PER_S - 1) / MS_PER_S;
}

auto source() -> Source { return s_source; }

}  // namespace locate

// NOLINTEND(readability-magic-numbers,readability-identifier-length)
