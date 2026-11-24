// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - geometry of the seconds bar that grows clockwise around the screen edge
 * (pure C++, unit tested on the host).
 *
 * The path starts at the top center, runs right along the top edge, down the right edge, left along the
 * bottom, up the left edge and back to the top center. A position on the path is a length in pixels
 * (0 .. perimeterLength()). segmentRects() returns the screen rectangles covering a length range, so the
 * bar can be drawn incrementally (only the newly grown part).
 */

#ifndef GRUCLOCK_PERIMETER_BAR_H
#define GRUCLOCK_PERIMETER_BAR_H

#include <cstddef>
#include <cstdint>

namespace perimeterbar {

struct Rect {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
};

static constexpr size_t MAX_RECTS = 5;  // a range can touch at most all 5 path segments

// Total path length for a square screen of `size` pixels.
auto perimeterLength(int16_t size) -> int32_t;

// Rectangles (bar thickness `thickness`) covering the path from `from` to `to` (pixels, from < to).
// Returns the number of rectangles written to `out` (0..MAX_RECTS).
auto segmentRects(int16_t size, int16_t thickness, int32_t from, int32_t to, Rect* out) -> size_t;

// Bar length for a point in the current minute: `millisInMinute` 0..59999 -> 0..perimeterLength.
auto lengthForMillis(int16_t size, int32_t millisInMinute) -> int32_t;

}  // namespace perimeterbar

#endif  // GRUCLOCK_PERIMETER_BAR_H
