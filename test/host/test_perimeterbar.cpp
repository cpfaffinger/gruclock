// SPDX-License-Identifier: GPL-3.0-or-later
// GruClock host tests for include/clock/PerimeterBar.h

#include "clock/PerimeterBar.h"

#include <cstdio>
#include <vector>

using namespace perimeterbar;

static int g_fail = 0;
static int g_pass = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (c) {                                                    \
            ++g_pass;                                               \
        } else {                                                    \
            ++g_fail;                                               \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); \
        }                                                           \
    } while (0)

static const int S = 240;
static const int T = 4;

static void paint(std::vector<int>& grid, int from, int to) {
    Rect r[MAX_RECTS];
    size_t n = segmentRects(S, T, from, to, r);
    for (size_t i = 0; i < n; ++i) {
        for (int y = r[i].y; y < r[i].y + r[i].h; ++y)
            for (int x = r[i].x; x < r[i].x + r[i].w; ++x) {
                if (x < 0 || y < 0 || x >= S || y >= S) {
                    grid.push_back(-1);  // out of screen marker (checked below)
                    continue;
                }
                grid[y * S + x] += 1;
            }
    }
}

static bool isBorder(int x, int y) { return x < T || y < T || x >= S - T || y >= S - T; }

int main() {
    CHECK(perimeterLength(S) == 960);
    CHECK(lengthForMillis(S, 0) == 0);
    CHECK(lengthForMillis(S, 30000) == 480);
    CHECK(lengthForMillis(S, 59999) < 960);
    CHECK(lengthForMillis(S, 60000) == 960);
    CHECK(lengthForMillis(S, -5) == 0);
    CHECK(lengthForMillis(S, 99999) == 960);

    // full bar covers exactly the border band, nothing inside, nothing off screen
    {
        std::vector<int> g(S * S, 0);
        paint(g, 0, perimeterLength(S));
        bool inside = g.size() == static_cast<size_t>(S * S);
        bool ok = true;
        for (int y = 0; y < S; ++y)
            for (int x = 0; x < S; ++x) {
                const int v = g[y * S + x];
                if (isBorder(x, y) && v == 0) ok = false;
                if (!isBorder(x, y) && v != 0) ok = false;
            }
        CHECK(inside);
        CHECK(ok);
    }
    // incremental drawing in tiny steps paints the same pixels as one full draw
    {
        std::vector<int> g(S * S, 0);
        int last = 0;
        for (int ms = 0; ms <= 60000; ms += 97) {
            int now = lengthForMillis(S, ms);
            paint(g, last, now);
            last = now;
        }
        paint(g, last, perimeterLength(S));
        bool ok = g.size() == static_cast<size_t>(S * S);
        for (int y = 0; y < S && ok; ++y)
            for (int x = 0; x < S; ++x)
                if (isBorder(x, y) != (g[y * S + x] != 0)) ok = false;
        CHECK(ok);
    }
    // clockwise order: first quarter of the path is top-right then down the right edge
    {
        Rect r[MAX_RECTS];
        size_t n = segmentRects(S, T, 0, 120, r);
        CHECK(n == 1 && r[0].x == 120 && r[0].y == 0 && r[0].w == 120 && r[0].h == T);
        n = segmentRects(S, T, 120, 130, r);
        CHECK(n == 1 && r[0].x == S - T && r[0].y == 0 && r[0].h == 10);
        n = segmentRects(S, T, 360, 370, r);  // start of bottom edge: right end
        CHECK(n == 1 && r[0].x == S - 10 && r[0].y == S - T && r[0].w == 10);
        n = segmentRects(S, T, 600, 610, r);  // start of left edge: bottom end
        CHECK(n == 1 && r[0].x == 0 && r[0].y == S - 10 && r[0].h == 10);
        n = segmentRects(S, T, 950, 960, r);  // last piece: top, just left of center
        CHECK(n == 1 && r[0].x == 110 && r[0].y == 0 && r[0].w == 10);
        n = segmentRects(S, T, 0, 960, r);
        CHECK(n == 5);
    }
    // invalid input
    {
        Rect r[MAX_RECTS];
        CHECK(segmentRects(S, T, 50, 50, r) == 0);
        CHECK(segmentRects(S, T, 60, 50, r) == 0);
        CHECK(segmentRects(S, 0, 0, 100, r) == 0);
        CHECK(segmentRects(S, T, 0, 100, nullptr) == 0);
        CHECK(segmentRects(S, T, -100, 5000, r) == 5);
    }
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
