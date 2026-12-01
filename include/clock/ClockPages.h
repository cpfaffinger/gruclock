// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - the three display pages (clock, date, "Neue Lage" countdown with party animation).
 *
 * Drawing is incremental (only changed digits / text fields are redrawn) so there is no flicker and the
 * main loop stays responsive. Colors are white on black for now (color schemes come later).
 */

#ifndef GRUCLOCK_CLOCK_PAGES_H
#define GRUCLOCK_CLOCK_PAGES_H

#include <Arduino.h>
#include "clock/TimeMath.h"

enum class ClockPage : uint8_t { Clock = 0, Date = 1, Countdown = 2 };

struct CountdownState {
    bool configured = false;  // a valid target is set
    bool timeValid = false;   // the clock has been synced
    int64_t targetEpoch = 0;
    timemath::Countdown countdown;
};

class ClockPages {
   public:
    static void begin();
    static void loop();

    // Another part of the firmware drew on the screen: keep it visible for `ms`, then redraw the page.
    static void pauseFor(uint32_t ms);
    static void requestFullRedraw();

    // Configuration (time zone, countdown, pages, duration) changed.
    static void onConfigChanged();

    // Show a page now (keeps it until the next scheduled page switch).
    static void showPage(ClockPage page);
    static auto currentPage() -> ClockPage;

    static auto countdownState() -> CountdownState;

    // True once every enabled page has been fully drawn at least once since boot (used for boot-loop detection).
    static auto allEnabledPagesRendered() -> bool;

    // Describes what is on the display right now, for the web-interface mirror:
    // {"screen":"page|info|other","page":n,"party":bool,"els":[...]} with elements
    //   ["r",x,y,w,h,radius,rgb565]                 filled (rounded) rectangle
    //   ["d",x,y,w,h,thickness,digit,rgb565]        7-segment digit (digit -1 = blank)
    //   ["t",x,y,size,rgb565,[cp437 bytes...]]      text in the built-in 6x8 font, black background
    static void frameJson(String& out);
};

#endif  // GRUCLOCK_CLOCK_PAGES_H
