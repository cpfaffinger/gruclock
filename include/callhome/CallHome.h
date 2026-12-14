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
 * The request is short and blocking (~0.1-0.5 s). The portal sets the interval in every answer (default 60 s); INFO
 * lines wait for it. Warnings and errors are sent sooner (default after 15 s), and so is a nearly full log buffer.
 * The configuration is sent on the first check-in of a boot, after every change and when the portal asks for it.
 *
 * Remote configuration: the portal can change the clock settings (time zone, NTP, pages, colours, countdown; the
 * fields of POST /api/v1/clock/config), never Wi-Fi, the API token or the portal URL. A change is signed with
 * HMAC-SHA256 under a key the portal sends once (trust on first use, kept in SecureStorage) and carries a revision
 * that must be newer than the last applied one (replay protection). The answer can also switch the locate screen
 * on or off ("locate_s", see clock/Locate.h; not signed, it only changes the screen for at most an hour). The next check-in reports the result. Changing
 * the portal URL on the clock removes the key, so a new portal gets its own.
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

/** remove the signing key for remote configuration (the portal URL changed) */
void forgetConfigKey();

}  // namespace callhome

#endif  // CALLHOME_H
