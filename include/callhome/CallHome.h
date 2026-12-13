// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock call-home: the clock reports itself to an open portal (GruClock-Web, default http://gruclock-admin.gleesh.net)
 * so a fleet of clocks can be watched in one place.
 *
 * Sent (POST <url>/api/v1/device/checkin, JSON): device id (from the chip id), a random device key (bound to
 * the id by the portal on first contact), firmware version, local IP, Wi-Fi name and signal, uptime, heap,
 * reset reason, the configuration WITHOUT secrets (no Wi-Fi passwords, no API token) and the new lines of the
 * system log. Nothing is sent while the URL is empty (switched off by the user).
 *
 * The request is short and blocking (~0.1-0.5 s). It runs every 15 minutes; INFO lines wait for it. Warnings and
 * errors are sent after 1 minute, and so is a nearly full log buffer (the portal can change both intervals).
 * Few requests on purpose: the portal may run on a free hosting plan with daily limits.
 *
 * Transport: plain HTTP by default. HTTPS (BearSSL) adds ~115 KB to the firmware; the ESP8266 then no longer has
 * room for an over-the-air update next to the running image (1 MB program area, 4m3m layout). Build with
 * -DCALLHOME_TLS=1 only for flashing over USB. The payload never contains Wi-Fi passwords or the API token.
 */
#ifndef CALLHOME_H
#define CALLHOME_H

#include <ArduinoJson.h>

#ifndef CALLHOME_TLS
#define CALLHOME_TLS 0
#endif

namespace callhome {

void begin();
void loop();

/** check in soon (after the URL was changed) */
void requestNow();

/** validate a portal URL: empty, or http(s)://host[:port][/path] without spaces or control characters */
bool isValidUrl(const char* url);

/** status for the web UI / API */
void fillStatus(JsonDocument& doc);

const char* deviceId();

}  // namespace callhome

#endif  // CALLHOME_H
