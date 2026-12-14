// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - "locate" (like the UID light of a server): the clock takes over the screen for a while with a
 * breathing blue frame, sonar rings rising from a pulsing dot and "HIER BIN ICH" with its device id and IP, so it
 * can be found among others.
 *
 * Started from the call-home portal (with a check-in answer) or locally with POST /api/v1/locate. It ends by
 * itself after the given time (at most MAX_SECONDS), or when it is switched off. The clock pages are redrawn
 * afterwards.
 */

#ifndef GRUCLOCK_LOCATE_H
#define GRUCLOCK_LOCATE_H

#include <cstdint>

namespace locate {

enum class Source : uint8_t { Local, Portal };

static constexpr uint32_t DEFAULT_SECONDS = 300;
static constexpr uint32_t MAX_SECONDS = 3600;

/** start (or extend/shorten) locating for `seconds` (1..MAX_SECONDS) */
void start(uint32_t seconds, Source source);
void stop();

/** draws while active; call from the main loop */
void loop();

auto active() -> bool;
auto remainingSeconds() -> uint32_t;
auto source() -> Source;

}  // namespace locate

#endif  // GRUCLOCK_LOCATE_H
