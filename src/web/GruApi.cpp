// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock API: clock/countdown settings, page control, prioritised Wi-Fi list, optional token protection.
 *
 *  GET  /api/v1/clock/config      time zone, NTP servers, page duration, enabled pages, countdown
 *  POST /api/v1/clock/config      partial update, validated as a whole (nothing is applied on error)
 *  GET  /api/v1/clock/state       current local time + countdown numbers (what the display shows)
 *  POST /api/v1/clock/page        {"page":0|1|2} show a page now
 *  GET  /api/v1/wifi/networks     saved networks in priority order (no passwords)
 *  POST /api/v1/wifi/networks     replace the list; an entry without "password" keeps the saved one
 *  GET  /api/v1/auth              {"enabled":bool,"token_set":bool}
 *  POST /api/v1/auth              {"enabled":bool}; enabling needs a set token sent as Bearer header
 *  GET  /api/v1/callhome          call-home status (portal URL, device id, last result)
 *  POST /api/v1/callhome          {"url":"https://..."} set the portal URL, "" switches call-home off
 *  GET  /api/v1/locate            {"active":bool,"remaining_s":n,"source":"local|portal"}
 *  POST /api/v1/locate            {"seconds":n} show the locate screen for n s (default 300, max 3600), 0 = off
 *
 * applyClockConfig() (Api.h) is shared with call-home: the portal can change the clock settings, never Wi-Fi, the
 * API token or the portal URL.
 */

// GruClock: display layout coordinates, bit masks, RGB565 values and ArduinoJson key access are clearer
// inline; these style-only rules are disabled for this file. All bugprone-* checks stay active.
// NOLINTBEGIN(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-misplaced-array-index,modernize-use-auto,readability-function-cognitive-complexity,modernize-raw-string-literal)

#include <Arduino.h>
#include <ArduinoJson.h>
#include <Logger.h>
#include <ctime>

#include "web/Webserver.h"
#include "web/Api.h"
#include "config/ConfigManager.h"
#include "ntp/NTPClient.h"
#include "clock/ClockPages.h"
#include "clock/TimeMath.h"
#include "clock/ColorMath.h"
#include "wireless/WiFiManager.h"
#include "callhome/CallHome.h"
#include "clock/Locate.h"

extern ConfigManager configManager;
extern NTPClient* ntpClient;

namespace {

constexpr int HTTP_OK = 200;
constexpr int HTTP_BAD_REQUEST = 400;
constexpr int HTTP_INTERNAL_ERROR = 500;
constexpr int TM_YEAR_BASE = 1900;

void sendJson(Webserver* ws, int code, JsonDocument& doc) {
    String out;
    serializeJson(doc, out);
    setCorsHeaders(ws);
    ws->raw().send(code, "application/json", out);
}

void sendError(Webserver* ws, int code, const String& message) {
    JsonDocument doc;
    doc["status"] = "error";
    doc["message"] = message;
    sendJson(ws, code, doc);
}

auto parseBody(Webserver* ws, JsonDocument& doc) -> bool {
    if (!ws->raw().hasArg("plain") || ws->raw().arg("plain").length() == 0) {
        sendError(ws, HTTP_BAD_REQUEST, "Missing JSON body");
        return false;
    }
    if (deserializeJson(doc, ws->raw().arg("plain")) || !doc.is<JsonObject>()) {
        sendError(ws, HTTP_BAD_REQUEST, "Invalid JSON");
        return false;
    }
    return true;
}

auto isHostname(const char* s) -> bool {
    for (const char* p = s; *p != '\0'; ++p) {
        const bool ok = isalnum(static_cast<unsigned char>(*p)) != 0 || *p == '.' || *p == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

auto isPosixTz(const char* s) -> bool {
    for (const char* p = s; *p != '\0'; ++p) {
        const bool ok = isalnum(static_cast<unsigned char>(*p)) != 0 || strchr("+-,./:<>", *p) != nullptr;
        if (!ok) {
            return false;
        }
    }
    return true;
}

auto hasControlChars(const char* s) -> bool {
    for (const auto* p = reinterpret_cast<const unsigned char*>(s); *p != 0; ++p) {
        if (*p < 0x20 || *p == 0x7F) {
            return true;
        }
    }
    return false;
}

// ---------------- clock config ----------------

void fillClockConfig(JsonDocument& doc) {
    doc["tz_name"] = configManager.tz_name.c_str();
    doc["timezone"] = configManager.tz_posix.c_str();
    doc["ntp_server"] = configManager.ntp_server.c_str();
    doc["ntp_server2"] = configManager.ntp_server2.c_str();
    doc["page_seconds"] = configManager.page_seconds;
    doc["pages"] = configManager.pages_mask;
    doc["countdown_target"] = configManager.countdown_target.c_str();
    doc["countdown_title"] = configManager.countdown_title.c_str();
    JsonArray durations = doc["page_durations"].to<JsonArray>();
    for (const auto duration : configManager.page_durations) {
        durations.add(duration);
    }
    doc["clock_show_seconds"] = configManager.clock_show_seconds;
    doc["clock_blink_colon"] = configManager.clock_blink_colon;
    doc["clock_seconds_bar"] = configManager.clock_seconds_bar;
    doc["color_rotate_seconds"] = configManager.color_rotate_seconds;
    JsonArray colors = doc["colors"].to<JsonArray>();
    for (const auto& style : configManager.page_styles) {
        JsonObject entry = colors.add<JsonObject>();
        char hex[8];
        colormath::formatHexColor(style.color, hex, sizeof hex);
        entry["mode"] = style.mode;
        entry["color"] = hex;
    }
}

void handleClockConfigGet(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument doc;
    fillClockConfig(doc);
    sendJson(ws, HTTP_OK, doc);
}

}  // namespace

auto applyClockConfig(JsonVariantConst in, String& error, uint32_t remoteRev) -> int {
    if (!in.is<JsonObjectConst>()) {
        error = "expected a JSON object";
        return HTTP_BAD_REQUEST;
    }

    // validate everything first, apply only if all fields are valid
    std::string tzName = configManager.tz_name;
    std::string tzPosix = configManager.tz_posix;
    std::string ntp1 = configManager.ntp_server;
    std::string ntp2 = configManager.ntp_server2;
    uint16_t pageSeconds = configManager.page_seconds;
    uint8_t pages = configManager.pages_mask;
    std::string target = configManager.countdown_target;
    std::string title = configManager.countdown_title;
    uint16_t durations[PAGE_COUNT];
    memcpy(durations, configManager.page_durations, sizeof durations);
    bool showSeconds = configManager.clock_show_seconds;
    bool blinkColon = configManager.clock_blink_colon;
    bool secondsBar = configManager.clock_seconds_bar;
    uint16_t rotateSeconds = configManager.color_rotate_seconds;
    PageStyle styles[PAGE_COUNT];
    memcpy(styles, configManager.page_styles, sizeof styles);

    if (!in["timezone"].isNull()) {
        const char* v = in["timezone"] | "";
        if (strlen(v) == 0 || strlen(v) > MAX_TZ_LEN || !isPosixTz(v)) {
            error = "timezone: invalid POSIX TZ string";
            return HTTP_BAD_REQUEST;
        }
        tzPosix = v;
    }
    if (!in["tz_name"].isNull()) {
        const char* v = in["tz_name"] | "";
        if (strlen(v) > MAX_TZ_NAME_LEN || hasControlChars(v)) {
            error = "tz_name: invalid";
            return HTTP_BAD_REQUEST;
        }
        tzName = v;
    }
    if (!in["ntp_server"].isNull()) {
        const char* v = in["ntp_server"] | "";
        if (strlen(v) == 0 || strlen(v) > MAX_NTP_LEN || !isHostname(v)) {
            error = "ntp_server: invalid host name";
            return HTTP_BAD_REQUEST;
        }
        ntp1 = v;
    }
    if (!in["ntp_server2"].isNull()) {
        const char* v = in["ntp_server2"] | "";
        if (strlen(v) > MAX_NTP_LEN || !isHostname(v)) {
            error = "ntp_server2: invalid host name";
            return HTTP_BAD_REQUEST;
        }
        ntp2 = v;
    }
    if (!in["page_seconds"].isNull()) {
        if (!in["page_seconds"].is<int>()) {
            error = "page_seconds: must be a number";
            return HTTP_BAD_REQUEST;
        }
        const int v = in["page_seconds"];
        if (v < MIN_PAGE_SECONDS || v > MAX_PAGE_SECONDS) {
            error = "page_seconds: 3..3600";
            return HTTP_BAD_REQUEST;
        }
        pageSeconds = static_cast<uint16_t>(v);
    }
    if (!in["pages"].isNull()) {
        if (!in["pages"].is<int>()) {
            error = "pages: must be a bit mask 1..7";
            return HTTP_BAD_REQUEST;
        }
        const int v = in["pages"];
        if (v < 1 || v > ALL_PAGES_MASK) {
            error = "pages: at least one page must be enabled (1..7)";
            return HTTP_BAD_REQUEST;
        }
        pages = static_cast<uint8_t>(v);
    }
    if (!in["countdown_target"].isNull()) {
        const char* v = in["countdown_target"] | "";
        timemath::LocalDateTime dt;
        if (strlen(v) != 0 && !timemath::parseLocalDateTime(v, dt)) {
            error = "countdown_target: expected YYYY-MM-DDTHH:MM (2000..2199) or empty";
            return HTTP_BAD_REQUEST;
        }
        target = v;
    }
    if (!in["countdown_title"].isNull()) {
        const char* v = in["countdown_title"] | "";
        if (strlen(v) > MAX_TITLE_LEN || hasControlChars(v)) {
            error = "countdown_title: max 24 bytes, no control characters";
            return HTTP_BAD_REQUEST;
        }
        title = v;
    }

    if (!in["page_durations"].isNull()) {
        if (!in["page_durations"].is<JsonArrayConst>() || in["page_durations"].as<JsonArrayConst>().size() != PAGE_COUNT) {
            error = "page_durations: array of 3 numbers (clock, date, countdown)";
            return HTTP_BAD_REQUEST;
        }
        size_t idx = 0;
        for (JsonVariantConst value : in["page_durations"].as<JsonArrayConst>()) {
            if (!value.is<int>() || value.as<int>() < MIN_PAGE_SECONDS || value.as<int>() > MAX_PAGE_SECONDS) {
                error = "page_durations: each 3..3600 seconds";
                return HTTP_BAD_REQUEST;
            }
            durations[idx++] = static_cast<uint16_t>(value.as<int>());
        }
    } else if (!in["page_seconds"].isNull()) {  // legacy: one value for all pages
        for (auto& duration : durations) {
            duration = pageSeconds;
        }
    }
    if (!in["clock_show_seconds"].isNull()) {
        if (!in["clock_show_seconds"].is<bool>()) {
            error = "clock_show_seconds: true or false";
            return HTTP_BAD_REQUEST;
        }
        showSeconds = in["clock_show_seconds"];
    }
    if (!in["clock_blink_colon"].isNull()) {
        if (!in["clock_blink_colon"].is<bool>()) {
            error = "clock_blink_colon: true or false";
            return HTTP_BAD_REQUEST;
        }
        blinkColon = in["clock_blink_colon"];
    }
    if (!in["clock_seconds_bar"].isNull()) {
        if (!in["clock_seconds_bar"].is<bool>()) {
            error = "clock_seconds_bar: true or false";
            return HTTP_BAD_REQUEST;
        }
        secondsBar = in["clock_seconds_bar"];
    }
    if (!in["color_rotate_seconds"].isNull()) {
        const int v = in["color_rotate_seconds"] | -1;
        if (!in["color_rotate_seconds"].is<int>() || v < colormath::MIN_ROTATE_SECONDS ||
            v > colormath::MAX_ROTATE_SECONDS) {
            error = "color_rotate_seconds: 2..3600";
            return HTTP_BAD_REQUEST;
        }
        rotateSeconds = static_cast<uint16_t>(v);
    }
    if (!in["colors"].isNull()) {
        if (!in["colors"].is<JsonArrayConst>() || in["colors"].as<JsonArrayConst>().size() != PAGE_COUNT) {
            error = "colors: array of 3 {mode, color} (clock, date, countdown)";
            return HTTP_BAD_REQUEST;
        }
        size_t idx = 0;
        for (JsonVariantConst entry : in["colors"].as<JsonArrayConst>()) {
            const int mode = entry["mode"] | -1;
            uint32_t rgb = 0;
            if (!entry["mode"].is<int>() || mode < 0 || mode > 2 || !colormath::parseHexColor(entry["color"] | "", rgb)) {
                error = "colors: mode 0 (fixed), 1 (seconds), 2 (rotate) and color #RRGGBB";
                return HTTP_BAD_REQUEST;
            }
            styles[idx].mode = static_cast<uint8_t>(mode);
            styles[idx].color = rgb;
            ++idx;
        }
    }

    const bool timeChanged =
        tzPosix != configManager.tz_posix || ntp1 != configManager.ntp_server || ntp2 != configManager.ntp_server2;

    configManager.tz_name = tzName;
    configManager.tz_posix = tzPosix;
    configManager.ntp_server = ntp1;
    configManager.ntp_server2 = ntp2;
    configManager.page_seconds = pageSeconds;
    configManager.pages_mask = pages;
    configManager.countdown_target = target;
    configManager.countdown_title = title;
    memcpy(configManager.page_durations, durations, sizeof durations);
    configManager.clock_show_seconds = showSeconds;
    configManager.clock_blink_colon = blinkColon;
    configManager.clock_seconds_bar = secondsBar;
    configManager.color_rotate_seconds = rotateSeconds;
    memcpy(configManager.page_styles, styles, sizeof styles);

    const uint32_t previousRev = configManager.remote_config_rev;
    if (remoteRev != 0) {
        configManager.remote_config_rev = remoteRev;
    }
    if (!configManager.save()) {
        configManager.remote_config_rev = previousRev;
        error = "Failed to save config";
        return HTTP_INTERNAL_ERROR;
    }
    if (timeChanged && ntpClient != nullptr) {
        ntpClient->applyConfig();  // sets TZ before the countdown target is converted below
    }
    ClockPages::onConfigChanged();
    return HTTP_OK;
}

namespace {

void handleClockConfigSet(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument in;
    if (!parseBody(ws, in)) {
        return;
    }
    String error;
    const int status = applyClockConfig(in.as<JsonVariantConst>(), error);
    if (status != HTTP_OK) {
        sendError(ws, status, error);
        return;
    }
    Logger::info("Clock configuration updated", "GruApi");

    JsonDocument doc;
    doc["status"] = "ok";
    fillClockConfig(doc);
    sendJson(ws, HTTP_OK, doc);
}

void handleClockState(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    const time_t now = time(nullptr);
    const CountdownState st = ClockPages::countdownState();

    JsonDocument doc;
    doc["time_valid"] = st.timeValid;
    doc["epoch"] = static_cast<int64_t>(now);
    struct tm lt {};
    localtime_r(&now, &lt);
    char buf[32];
    snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d:%02d", lt.tm_year + TM_YEAR_BASE, lt.tm_mon + 1, lt.tm_mday,
             lt.tm_hour, lt.tm_min, lt.tm_sec);
    doc["local_time"] = buf;
    doc["weekday"] = lt.tm_wday;
    doc["dst"] = lt.tm_isdst > 0;
    doc["tz_name"] = configManager.tz_name.c_str();
    doc["page"] = static_cast<int>(ClockPages::currentPage());
    doc["free_heap"] = ESP.getFreeHeap();  // NOLINT(readability-static-accessed-through-instance)
    doc["max_free_block"] = ESP.getMaxFreeBlockSize();  // NOLINT(readability-static-accessed-through-instance)
    doc["uptime_s"] = millis() / 1000;
    doc["reset_reason"] = EspClass::getResetReason();

    JsonObject cd = doc["countdown"].to<JsonObject>();
    cd["configured"] = st.configured;
    cd["target"] = configManager.countdown_target.c_str();
    cd["target_epoch"] = st.targetEpoch;
    cd["reached"] = st.countdown.reached;
    cd["total_seconds"] = st.countdown.totalSeconds;
    cd["days"] = st.countdown.days;
    cd["workdays"] = st.countdown.workdays;
    cd["hours"] = st.countdown.hours;
    cd["minutes"] = st.countdown.minutes;
    timemath::formatHms(st.countdown.totalSeconds, buf, sizeof buf);
    cd["hms"] = buf;

    sendJson(ws, HTTP_OK, doc);
}

void handleClockPage(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument in;
    if (!parseBody(ws, in)) {
        return;
    }
    if (!in["page"].is<int>()) {
        sendError(ws, HTTP_BAD_REQUEST, "page: 0 (clock), 1 (date) or 2 (countdown)");
        return;
    }
    const int page = in["page"];
    if (page < 0 || page >= PAGE_COUNT) {
        sendError(ws, HTTP_BAD_REQUEST, "page: 0 (clock), 1 (date) or 2 (countdown)");
        return;
    }
    ClockPages::showPage(static_cast<ClockPage>(page));
    JsonDocument doc;
    doc["status"] = "ok";
    doc["page"] = page;
    sendJson(ws, HTTP_OK, doc);
}

void handleDisplayFrame(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    String out;
    ClockPages::frameJson(out);
    setCorsHeaders(ws);
    ws->raw().send(HTTP_OK, "application/json", out);
}

// ---------------- Wi-Fi list ----------------

void handleWifiNetworksGet(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument doc;
    JsonArray arr = doc["networks"].to<JsonArray>();
    for (const auto& cred : configManager.wifiList) {
        JsonObject o = arr.add<JsonObject>();
        o["ssid"] = cred.ssid.c_str();
        o["has_password"] = !cred.password.empty();
    }
    doc["max"] = MAX_WIFI_NETWORKS;
    doc["connected"] = WiFiManager::isConnected();
    doc["connected_ssid"] = WiFiManager::isConnected() ? WiFiManager::getConnectedSSID() : String("");
    sendJson(ws, HTTP_OK, doc);
}

void handleWifiNetworksSet(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument in;
    if (!parseBody(ws, in)) {
        return;
    }
    if (!in["networks"].is<JsonArray>()) {
        sendError(ws, HTTP_BAD_REQUEST, "networks: array expected");
        return;
    }
    JsonArray arr = in["networks"].as<JsonArray>();
    if (arr.size() > MAX_WIFI_NETWORKS) {
        sendError(ws, HTTP_BAD_REQUEST, "networks: at most 5 entries");
        return;
    }

    std::vector<WifiCredential> next;
    for (JsonObject entry : arr) {
        const char* ssid = entry["ssid"] | "";
        const size_t ssidLen = strlen(ssid);
        if (ssidLen == 0 || ssidLen > MAX_SSID_LEN) {
            sendError(ws, HTTP_BAD_REQUEST, "ssid: 1..32 characters");
            return;
        }
        for (const auto& existing : next) {
            if (existing.ssid == ssid) {
                sendError(ws, HTTP_BAD_REQUEST, String("duplicate ssid: ") + ssid);
                return;
            }
        }
        std::string password;
        if (!entry["password"].isNull()) {
            const char* pw = entry["password"] | "";
            const size_t pwLen = strlen(pw);
            if (pwLen != 0 && (pwLen < MIN_WIFI_PASS_LEN || pwLen > MAX_WIFI_PASS_LEN)) {
                sendError(ws, HTTP_BAD_REQUEST, String("password for ") + ssid + ": empty (open network) or 8..63");
                return;
            }
            password = pw;
        } else {
            for (const auto& saved : configManager.wifiList) {  // keep the saved password
                if (saved.ssid == ssid) {
                    password = saved.password;
                }
            }
        }
        next.push_back({ssid, password});
    }

    const std::vector<WifiCredential> previous = configManager.wifiList;
    configManager.wifiList = next;
    if (!configManager.saveWifiList()) {
        configManager.wifiList = previous;
        sendError(ws, HTTP_INTERNAL_ERROR, "Failed to store the Wi-Fi list");
        return;
    }
    Logger::info((String("Wi-Fi list saved (") + String(next.size()) + " networks)").c_str(), "GruApi");
    handleWifiNetworksGet(ws);
}

// ---------------- optional token protection ----------------

void handleAuthGet(Webserver* ws) {
    JsonDocument doc;
    doc["enabled"] = configManager.api_auth_enabled;
    doc["token_set"] = strlen(configManager.getApiToken()) > 0;
    sendJson(ws, HTTP_OK, doc);
}

void handleAuthSet(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument in;
    if (!parseBody(ws, in)) {
        return;
    }
    if (!in["enabled"].is<bool>()) {
        sendError(ws, HTTP_BAD_REQUEST, "enabled: true or false");
        return;
    }
    const bool enable = in["enabled"];
    if (enable) {
        // never lock the user out: a token must exist and the caller must already send it
        if (strlen(configManager.getApiToken()) == 0) {
            sendError(ws, HTTP_BAD_REQUEST, "Set an API token first");
            return;
        }
        if (!bearerTokenMatches(ws)) {
            sendError(ws, HTTP_BAD_REQUEST, "Send the current token (Authorization: Bearer ...) to enable protection");
            return;
        }
    }
    configManager.api_auth_enabled = enable;
    if (!configManager.save()) {
        sendError(ws, HTTP_INTERNAL_ERROR, "Failed to save config");
        return;
    }
    Logger::info(enable ? "API token protection enabled" : "API token protection disabled", "GruApi");
    handleAuthGet(ws);
}

// ---------------- call-home ----------------

void handleCallHomeGet(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument doc;
    callhome::fillStatus(doc);
    sendJson(ws, HTTP_OK, doc);
}

void handleCallHomeSet(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument in;
    if (!parseBody(ws, in)) {
        return;
    }
    if (!in["url"].is<const char*>()) {
        sendError(ws, HTTP_BAD_REQUEST, "url: string (empty = off)");
        return;
    }
    String url = in["url"].as<const char*>();
    url.trim();
    while (url.endsWith("/")) {
        url.remove(url.length() - 1);
    }
    if (!callhome::isValidUrl(url.c_str())) {
        sendError(ws, HTTP_BAD_REQUEST,
                  CALLHOME_TLS ? "url: http(s)://host[:port][/path], max 120 characters"
                               : "url: http://host[:port][/path], max 120 characters (no https in this firmware)");
        return;
    }
    const std::string previous = configManager.callhome_url;
    configManager.callhome_url = url.c_str();
    if (!configManager.save()) {
        configManager.callhome_url = previous;
        sendError(ws, HTTP_INTERNAL_ERROR, "Failed to save config");
        return;
    }
    if (previous != configManager.callhome_url) {
        callhome::forgetConfigKey();  // a new portal must not use the signing key of the previous one
    }
    Logger::info(url.length() > 0 ? (String("Call-home URL set to ") + url).c_str() : "Call-home switched off",
                 "GruApi");
    callhome::requestNow();
    handleCallHomeGet(ws);
}

// ---------------- locate ----------------

void handleLocateGet(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument doc;
    doc["active"] = locate::active();
    doc["remaining_s"] = locate::remainingSeconds();
    doc["source"] = locate::source() == locate::Source::Portal ? "portal" : "local";
    sendJson(ws, HTTP_OK, doc);
}

void handleLocateSet(Webserver* ws) {
    if (!requireBearerToken(ws)) {
        return;
    }
    JsonDocument in;
    if (!parseBody(ws, in)) {
        return;
    }
    uint32_t seconds = locate::DEFAULT_SECONDS;
    if (!in["seconds"].isNull()) {
        if (!in["seconds"].is<uint32_t>() || in["seconds"].as<uint32_t>() > locate::MAX_SECONDS) {
            sendError(ws, HTTP_BAD_REQUEST, "seconds: 0 (off) .. 3600");
            return;
        }
        seconds = in["seconds"];
    }
    locate::start(seconds, locate::Source::Local);  // 0 stops
    handleLocateGet(ws);
}

}  // namespace

void registerGruClockApi(Webserver* webserver) {
    auto& srv = webserver->raw();
    srv.on("/api/v1/clock/config", HTTP_GET, [webserver]() { handleClockConfigGet(webserver); });
    srv.on("/api/v1/clock/config", HTTP_POST, [webserver]() { handleClockConfigSet(webserver); });
    srv.on("/api/v1/clock/state", HTTP_GET, [webserver]() { handleClockState(webserver); });
    srv.on("/api/v1/clock/page", HTTP_POST, [webserver]() { handleClockPage(webserver); });
    srv.on("/api/v1/display/frame", HTTP_GET, [webserver]() { handleDisplayFrame(webserver); });
    srv.on("/api/v1/wifi/networks", HTTP_GET, [webserver]() { handleWifiNetworksGet(webserver); });
    srv.on("/api/v1/wifi/networks", HTTP_POST, [webserver]() { handleWifiNetworksSet(webserver); });
    srv.on("/api/v1/auth", HTTP_GET, [webserver]() { handleAuthGet(webserver); });
    srv.on("/api/v1/auth", HTTP_POST, [webserver]() { handleAuthSet(webserver); });
    srv.on("/api/v1/callhome", HTTP_GET, [webserver]() { handleCallHomeGet(webserver); });
    srv.on("/api/v1/callhome", HTTP_POST, [webserver]() { handleCallHomeSet(webserver); });
    srv.on("/api/v1/locate", HTTP_GET, [webserver]() { handleLocateGet(webserver); });
    srv.on("/api/v1/locate", HTTP_POST, [webserver]() { handleLocateSet(webserver); });
}

// NOLINTEND(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-misplaced-array-index,modernize-use-auto,readability-function-cognitive-complexity,modernize-raw-string-literal)
