// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - single, validated write path for all firmware / filesystem uploads.
 *
 * Used by the browser page /update (normal + rescue mode), the web UI API (/api/v1/ota/fw|fs) and the
 * rescue API (/api/v1/rescue/ota):
 *  - Filesystem: the LittleFS geometry is checked on the first chunk BEFORE anything is written
 *    (filesystem updates overwrite the live filesystem directly, there is no staging area).
 *  - Firmware: header checked on the first chunk, the whole image is scanned while it is written into the
 *    staging area, and it is only activated (Update.end) if it is a GruClock or original SmallTV-Ultra image.
 */

#ifndef GRUCLOCK_SAFE_UPDATE_H
#define GRUCLOCK_SAFE_UPDATE_H

#include <Arduino.h>
#include <ESP8266WebServer.h>

namespace safeupdate {

// Start a new upload. Nothing is written yet.
void start(bool filesystem);
// Feed the next chunk. Returns false once the upload has been rejected or failed.
bool write(const uint8_t* data, size_t len);
// Finish: validates and activates the image. Returns true on success.
bool finish();
// Abort (connection lost / cancel). Safe to call at any time.
void abort();

bool active();
bool failed();
bool isFilesystem();
size_t bytesWritten();
const String& lastError();

// Browser update page (GET form + POST upload) at `path` on the given server.
void registerPage(ESP8266WebServer& server, const char* path);

}  // namespace safeupdate

#endif  // GRUCLOCK_SAFE_UPDATE_H
