// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - single, validated write path for all firmware / filesystem uploads (see SafeUpdate.h).
 */

// GruClock: display layout coordinates, bit masks, RGB565 values and ArduinoJson key access are clearer
// inline; these style-only rules are disabled for this file. All bugprone-* checks stay active.
// NOLINTBEGIN(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-misplaced-array-index,modernize-use-auto,readability-function-cognitive-complexity,modernize-raw-string-literal)

#include "boot/SafeUpdate.h"

#include <Updater.h>
#include <LittleFS.h>
#include <flash_hal.h>
#include <Logger.h>

#include "boot/ImageCheck.h"
#include "config/ConfigManager.h"
#include "boot/RescueMode.h"
#include "display/DisplayManager.h"
#include "project_version.h"

extern ConfigManager configManager;

namespace safeupdate {

static constexpr const char* TAG = "SafeUpdate";
static constexpr uint32_t SKETCH_RESERVE = 0x1000;
static constexpr uint32_t SECTOR_MASK = 0xFFFFF000;
static constexpr unsigned long REBOOT_DELAY_MS = 500;
static constexpr int HTTP_OK = 200;
static constexpr int HTTP_BAD_REQUEST = 400;

static bool s_active = false;
static bool s_failed = false;
static bool s_filesystem = false;
static bool s_begun = false;
static size_t s_written = 0;
static String s_error;
static imagecheck::FirmwareScanner s_scanner;

static void reject(const String& message) {
    if (!s_failed) {
        s_error = message;
        Logger::error((String("Update rejected: ") + message).c_str(), TAG);
    }
    s_failed = true;
    if (s_begun && Update.isRunning()) {
        // Firmware: never finished here (see write()), so end(false) discards the staged image.
        // Filesystem: whatever was written stays written; /update keeps working (it lives in the firmware).
        Update.end(false);
    }
    s_begun = false;
}

void start(bool filesystem) {
    if (s_begun && Update.isRunning()) {
        Update.end(false);
    }
    s_active = true;
    s_failed = false;
    s_filesystem = filesystem;
    s_begun = false;
    s_written = 0;
    s_error = "";
    s_scanner.reset();
    Logger::info(filesystem ? "Filesystem upload started" : "Firmware upload started", TAG);
}

static auto beginUpdate(const uint8_t* data, size_t len) -> bool {
    if (s_filesystem) {
        const imagecheck::Verdict v = imagecheck::checkFilesystemHeader(data, len);
        if (v != imagecheck::Verdict::Ok) {
            reject(imagecheck::verdictText(v));
            return false;
        }
        // a playing GIF reads from LittleFS: stop it before the filesystem is unmounted
        if (DisplayManager::isGifPlaying()) {
            DisplayManager::stopGif();
        }
        LittleFS.end();
        if (!Update.begin(static_cast<size_t>(FS_end - FS_start), U_FS)) {
            LittleFS.begin();  // nothing written yet: mount the old filesystem again
            reject(String("Update.begin failed: ") + Update.getErrorString());
            return false;
        }
    } else {
        const imagecheck::Verdict v = imagecheck::checkFirmwareHeader(data, len);
        if (v != imagecheck::Verdict::Ok) {
            reject(imagecheck::verdictText(v));
            return false;
        }
        const uint32_t maxSketchSpace =
            (ESP.getFreeSketchSpace() - SKETCH_RESERVE) & SECTOR_MASK;  // NOLINT(readability-static-accessed-through-instance)
        if (!Update.begin(maxSketchSpace, U_FLASH)) {
            reject(String("Update.begin failed: ") + Update.getErrorString());
            return false;
        }
    }
    s_begun = true;
    return true;
}

auto write(const uint8_t* data, size_t len) -> bool {
    if (!s_active || s_failed) {
        return false;
    }
    if (len == 0) {
        return true;
    }
    if (!s_begun && !beginUpdate(data, len)) {
        return false;
    }
    // A firmware image must never fill the staging area completely: Update.end(false) can only discard
    // an unfinished update, so this keeps "reject after the last chunk" safe.
    if (!s_filesystem && s_written + len >= Update.size()) {
        reject(imagecheck::verdictText(imagecheck::Verdict::TooLarge));
        return false;
    }
    if (!s_filesystem) {
        s_scanner.add(data, len);
    }
    if (Update.write(const_cast<uint8_t*>(data), len) != len) {
        reject(String("write failed: ") + Update.getErrorString());
        return false;
    }
    s_written += len;
    return true;
}

auto finish() -> bool {
    if (!s_active) {
        return false;
    }
    s_active = false;
    if (s_failed) {
        return false;
    }
    if (!s_begun) {
        reject(imagecheck::verdictText(imagecheck::Verdict::TooShort));
        return false;
    }
    if (s_filesystem && s_written != static_cast<size_t>(FS_end - FS_start)) {
        // the data is already written (no staging for filesystems); report it, /update stays available
        reject(String("filesystem image has the wrong size (") + String(s_written) + " bytes)");
        return false;
    }
    if (!s_filesystem) {
        const imagecheck::Verdict v = s_scanner.verdict();
        if (v != imagecheck::Verdict::Ok) {
            reject(imagecheck::verdictText(v));
            return false;
        }
        Logger::info(s_scanner.hasGruClockMarker() ? "Image check: GruClock firmware"
                                                   : "Image check: original SmallTV-Ultra firmware",
                     TAG);
    }
    if (!Update.end(true)) {
        s_begun = false;
        reject(String("Update.end failed: ") + Update.getErrorString());
        return false;
    }
    s_begun = false;
    if (s_filesystem) {
        LittleFS.begin();
        // GruClock: the new image brings its own /config.json. Write the settings that are in RAM back,
        // so a filesystem update never loses the countdown, colors, pages, NTP or time zone settings.
        // Only for GruClock filesystems: the original GeekMagic image has its own /config.json (with its
        // Wi-Fi credentials) that must not be replaced when going back to stock.
        if (configManager.loadAttempted && LittleFS.exists("/web/clock.html")) {
            if (configManager.save()) {
                Logger::info("Settings kept: /config.json rewritten after filesystem update", TAG);
            } else {
                Logger::warn("Could not rewrite /config.json after filesystem update", TAG);
            }
        }
    }
    Logger::info((String("Update OK (") + String(s_written) + " bytes)").c_str(), TAG);
    return true;
}

void abort() {
    if (s_active || s_begun) {
        reject("upload aborted");
    }
    s_active = false;
}

auto active() -> bool { return s_active; }
auto failed() -> bool { return s_failed; }
auto isFilesystem() -> bool { return s_filesystem; }
auto bytesWritten() -> size_t { return s_written; }
auto lastError() -> const String& { return s_error; }

static const char UPDATE_PAGE[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>GruClock Update</title>
<style>body{font-family:sans-serif;max-width:560px;margin:2em auto;padding:0 1em}form{margin:1.5em 0;padding:1em;border:1px solid #888;border-radius:8px}
input[type=submit]{margin-top:.8em;padding:.5em 1.2em}</style></head><body>
<h2>GruClock Update</h2><p>Laufende Version: <b>%VERSION%</b></p>
<p>Akzeptiert werden nur GruClock-Firmware, die originale SmallTV-Ultra-Firmware und Dateisystem-Abbilder mit
passendem Layout. Andere Dateien werden abgelehnt, bevor etwas aktiviert wird.</p>
<form method="POST" enctype="multipart/form-data" onsubmit="try{localStorage.setItem('gruUploadActive',Date.now())}catch(e){}"><b>Firmware</b> (.bin)<br>
<input type="file" accept=".bin" name="firmware"><br><input type="submit" value="Firmware aktualisieren"></form>
<form method="POST" enctype="multipart/form-data" onsubmit="try{localStorage.setItem('gruUploadActive',Date.now())}catch(e){}"><b>Dateisystem</b> (littlefs .bin)<br>
<input type="file" accept=".bin" name="filesystem"><br><input type="submit" value="Dateisystem aktualisieren"></form>
<p>W&auml;hrend des Updates das Ger&auml;t nicht vom Strom trennen.</p></body></html>)HTML";

void registerPage(ESP8266WebServer& server, const char* path) {
    ESP8266WebServer* srv = &server;

    server.on(path, HTTP_GET, [srv]() {
        String page = FPSTR(UPDATE_PAGE);
        page.replace("%VERSION%", PROJECT_VER_STR);
        srv->sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
        srv->send(HTTP_OK, "text/html", page);
    });

    server.on(
        path, HTTP_POST,
        [srv]() {
            if (!safeupdate::failed() && safeupdate::bytesWritten() > 0) {
                srv->send(HTTP_OK, "text/html",
                          "<META http-equiv=\"refresh\" content=\"15;URL=/\">Update Success! Rebooting...");
                delay(REBOOT_DELAY_MS);
                RescueMode::markBootStable();  // GruClock: an intentional restart is not a failed boot
                ESP.restart();  // NOLINT(readability-static-accessed-through-instance)
            } else {
                const String err = safeupdate::lastError().length() > 0 ? safeupdate::lastError() : String("no data");
                srv->send(HTTP_BAD_REQUEST, "text/plain", String("Update error: ") + err);
            }
        },
        [srv]() {
            HTTPUpload& upload = srv->upload();
            switch (upload.status) {
                case UPLOAD_FILE_START:
                    safeupdate::start(upload.name == "filesystem");
                    break;
                case UPLOAD_FILE_WRITE:
                    safeupdate::write(upload.buf, upload.currentSize);
                    break;
                case UPLOAD_FILE_END:
                    safeupdate::finish();
                    break;
                case UPLOAD_FILE_ABORTED:
                    safeupdate::abort();
                    break;
                default:
                    break;
            }
        });
}

}  // namespace safeupdate

// NOLINTEND(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-misplaced-array-index,modernize-use-auto,readability-function-cognitive-complexity,modernize-raw-string-literal)
