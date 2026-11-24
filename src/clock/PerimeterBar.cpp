// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - seconds bar geometry (see include/clock/PerimeterBar.h).
 */

// GruClock: geometry is clearer with short names; style-only rules off for this file (bugprone-* active).
// NOLINTBEGIN(readability-identifier-length,readability-magic-numbers,modernize-avoid-c-arrays)

#include "clock/PerimeterBar.h"

namespace perimeterbar {

auto perimeterLength(int16_t size) -> int32_t { return 4 * static_cast<int32_t>(size); }

auto lengthForMillis(int16_t size, int32_t millisInMinute) -> int32_t {
    if (millisInMinute <= 0) {
        return 0;
    }
    if (millisInMinute >= 60000) {
        return perimeterLength(size);
    }
    return static_cast<int32_t>(static_cast<int64_t>(perimeterLength(size)) * millisInMinute / 60000);
}

auto segmentRects(int16_t size, int16_t thickness, int32_t from, int32_t to, Rect* out) -> size_t {
    const int32_t total = perimeterLength(size);
    if (out == nullptr || thickness <= 0 || size <= thickness) {
        return 0;
    }
    if (from < 0) {
        from = 0;
    }
    if (to > total) {
        to = total;
    }
    if (from >= to) {
        return 0;
    }
    const int32_t s = size;
    const int32_t half = s / 2;
    const int32_t t = thickness;
    // path segments: [start, end) along the path, and how they map to the screen
    struct Seg {
        int32_t start;
        int32_t end;
    };
    const Seg segs[5] = {
        {0, s - half},              // top, center -> right
        {s - half, 2 * s - half},   // right, top -> bottom
        {2 * s - half, 3 * s - half},  // bottom, right -> left
        {3 * s - half, 4 * s - half},  // left, bottom -> top
        {4 * s - half, 4 * s},      // top, left -> center
    };
    size_t n = 0;
    for (int i = 0; i < 5; ++i) {
        const int32_t a = from > segs[i].start ? from : segs[i].start;
        const int32_t b = to < segs[i].end ? to : segs[i].end;
        if (a >= b) {
            continue;
        }
        const int32_t a0 = a - segs[i].start;  // offset inside the segment
        const int32_t len = b - a;
        Rect r{};
        switch (i) {
            case 0:  // x from half to s, y = 0
                r = {static_cast<int16_t>(half + a0), 0, static_cast<int16_t>(len), static_cast<int16_t>(t)};
                break;
            case 1:  // y from 0 to s, x = s - t
                r = {static_cast<int16_t>(s - t), static_cast<int16_t>(a0), static_cast<int16_t>(t), static_cast<int16_t>(len)};
                break;
            case 2:  // x from s down to 0, y = s - t
                r = {static_cast<int16_t>(s - a0 - len), static_cast<int16_t>(s - t), static_cast<int16_t>(len), static_cast<int16_t>(t)};
                break;
            case 3:  // y from s down to 0, x = 0
                r = {0, static_cast<int16_t>(s - a0 - len), static_cast<int16_t>(t), static_cast<int16_t>(len)};
                break;
            default:  // x from 0 to half, y = 0
                r = {static_cast<int16_t>(a0), 0, static_cast<int16_t>(len), static_cast<int16_t>(t)};
                break;
        }
        out[n++] = r;
    }
    return n;
}

}  // namespace perimeterbar

// NOLINTEND(readability-identifier-length,readability-magic-numbers,modernize-avoid-c-arrays)
