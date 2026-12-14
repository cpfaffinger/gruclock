// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock call-home, see include/callhome/CallHome.h
 */

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <bearssl/bearssl_hmac.h>
#if CALLHOME_TLS
#include <WiFiClientSecureBearSSL.h>
#endif
#include <Logger.h>
#include <algorithm>
#include <array>
#include <ctime>
#include <memory>

#include "callhome/CallHome.h"
#include "boot/SafeUpdate.h"
#include "clock/Locate.h"
#include "clock/ColorMath.h"
#include "config/ConfigManager.h"
#include "project_version.h"
#include "web/Api.h"
#include "wireless/WiFiManager.h"

extern ConfigManager configManager;
extern WiFiManager* wifiManager;

// GruClock: ArduinoJson key access and short loop variables are clearer inline; these style-only rules are
// disabled for this file (as in GruApi.cpp). All bugprone-* checks stay active.
// NOLINTBEGIN(readability-misplaced-array-index,readability-identifier-length,modernize-avoid-c-arrays,readability-magic-numbers)

namespace callhome {
namespace {

constexpr const char* TAG = "CallHome";
constexpr const char* KEY_NAME = "callhome_key";
constexpr const char* CFG_KEY_NAME = "callhome_cfg";  // signing key for configuration changes from the portal
constexpr const char* CHECKIN_PATH = "/api/v1/device/checkin";
constexpr const char* MODEL = "SmallTV-Ultra";

constexpr uint32_t MS_PER_S = 1000;
constexpr uint32_t FIRST_DELAY_MS = 20000;  // let Wi-Fi, NTP and the pages settle after boot
constexpr uint32_t REQUEST_NOW_DELAY_MS = 2000;
constexpr uint32_t FOLLOW_UP_DELAY_MS = 3000;  // report a configuration change (or the requested config) right away
constexpr uint32_t DEFAULT_INTERVAL_S = 60;      // the portal tells the clock its interval in every response
constexpr uint32_t DEFAULT_LOG_INTERVAL_S = 15;  // earliest early check-in for warnings/errors
constexpr uint32_t MIN_INTERVAL_S = 10;
constexpr uint32_t MAX_INTERVAL_S = 3600;
constexpr uint32_t MIN_BACKOFF_S = 30;
constexpr uint32_t MAX_BACKOFF_S = 900;
constexpr uint32_t LOW_MEMORY_RETRY_S = 60;
constexpr uint32_t TIMEOUT_MS = 8000;
constexpr size_t MAX_LINES_PER_REQUEST = 20;
// INFO lines wait for the regular check-in; send earlier when the RAM log buffer is this full (no lines lost)
constexpr size_t PENDING_LINES_FLUSH = LOG_BUFFER_MAX_ENTRIES * 3 / 4;
constexpr size_t MAX_RESPONSE_LEN = 1536;  // a configuration change from the portal is up to 1 KB
constexpr size_t MAX_CONFIG_DATA = 1024;
constexpr size_t MAC_BYTES = 32;  // HMAC-SHA256
constexpr size_t MAX_RESULT_LEN = 120;
constexpr size_t MAX_HEADER_LINE = 256;
#if CALLHOME_TLS
// BearSSL needs a 4 KB receive buffer here: the certificate record of the portal (Cloudflare) is ~2.5 KB and the
// responses are tiny. Together with the BearSSL stack this needs ~15 KB of free heap during the request.
constexpr uint16_t TLS_RX_BUFFER = 4096;
constexpr uint16_t TLS_TX_BUFFER = 512;
constexpr uint32_t MIN_FREE_HEAP_TLS = 14500;
#endif
constexpr uint32_t MIN_FREE_HEAP_PLAIN = 6000;
constexpr uint16_t HTTP_PORT = 80;
constexpr uint16_t HTTPS_PORT = 443;
constexpr int HTTP_OK_MIN = 200;
constexpr int HTTP_OK_MAX = 299;
constexpr int HTTP_FORBIDDEN = 403;
constexpr size_t KEY_BYTES = 16;
constexpr size_t KEY_HEX_LEN = KEY_BYTES * 2;
constexpr uint32_t FNV_OFFSET = 2166136261U;
constexpr uint32_t FNV_PRIME = 16777619U;
constexpr time_t VALID_TIME_EPOCH = 1700000000;
constexpr int STATUS_CODE_OFFSET = 9;  // "HTTP/1.1 200"
constexpr int HEX_BASE = 16;
constexpr int DEC_BASE = 10;
constexpr uint32_t BYTE_MASK = 0xFF;
constexpr int BITS_PER_BYTE = 8;
constexpr size_t ID_BUF = 16;
constexpr size_t BOOT_BUF = 9;
constexpr size_t COLOR_BUF = 8;

struct Url {
    bool https = false;
    String host;
    uint16_t port = 0;
    String path;  // base path without trailing slash
};

char s_id[ID_BUF] = "";
String s_key;
char s_boot[BOOT_BUF] = "";
bool s_started = false;

uint32_t s_nextMs = FIRST_DELAY_MS;
uint32_t s_lastAttemptMs = 0;
uint32_t s_lastOkMs = 0;
uint32_t s_intervalS = DEFAULT_INTERVAL_S;
uint32_t s_logIntervalS = DEFAULT_LOG_INTERVAL_S;
uint32_t s_backoffS = 0;
uint32_t s_sentSeq = 0;  // next log sequence number to send
uint32_t s_scannedSeq = 0;  // log lines below this number were checked for warnings/errors
uint32_t s_urgentEnd = 0;   // 1 + sequence number of the newest warning/error line
uint32_t s_configHash = 0;
bool s_configSent = false;

String s_cfgKey;               // signing key for configuration changes, empty until the portal sent one
uint32_t s_remoteRev = 0;      // newest change revision handled in this boot (applied or refused as invalid)
String s_remoteResult;         // result of the newest change received: "ok" or "error: ..."
uint32_t s_resultRev = 0;      // revision that result belongs to

bool s_lastOk = false;
bool s_haveResult = false;
int s_lastHttp = 0;
String s_lastError;
uint32_t s_okCount = 0;
uint32_t s_failCount = 0;
uint32_t s_lastDurationMs = 0;
uint32_t s_tlsHeap = 0;

#if CALLHOME_TLS
BearSSL::Session s_session;  // TLS session resumption: later check-ins skip the expensive key exchange
#endif

auto parseUrl(const char* raw, Url& out) -> bool {
    String url(raw);
    if (url.startsWith("https://")) {
        if (!CALLHOME_TLS) {
            return false;  // this build has no TLS (see CALLHOME_TLS in CallHome.h)
        }
        out.https = true;
        url.remove(0, strlen("https://"));
    } else if (url.startsWith("http://")) {
        out.https = false;
        url.remove(0, strlen("http://"));
    } else {
        return false;
    }
    const int slash = url.indexOf('/');
    String hostPort = slash >= 0 ? url.substring(0, slash) : url;
    out.path = slash >= 0 ? url.substring(slash) : String();
    while (out.path.endsWith("/")) {
        out.path.remove(out.path.length() - 1);
    }
    const int colon = hostPort.indexOf(':');
    out.port = out.https ? HTTPS_PORT : HTTP_PORT;
    if (colon >= 0) {
        const long port = hostPort.substring(colon + 1).toInt();
        if (port <= 0 || port > UINT16_MAX) {
            return false;
        }
        out.port = static_cast<uint16_t>(port);
        hostPort.remove(colon);
    }
    if (hostPort.length() == 0) {
        return false;
    }
    for (size_t i = 0; i < hostPort.length(); ++i) {
        const char c = hostPort.charAt(i);
        if (isalnum(static_cast<unsigned char>(c)) == 0 && c != '.' && c != '-') {
            return false;
        }
    }
    out.host = hostPort;
    return true;
}

auto fnv1a(const String& text) -> uint32_t {
    uint32_t hash = FNV_OFFSET;
    for (size_t i = 0; i < text.length(); ++i) {
        hash ^= static_cast<uint8_t>(text.charAt(i));
        hash *= FNV_PRIME;
    }
    return hash;
}

auto isHexKey(const String& key) -> bool {
    if (key.length() != KEY_HEX_LEN) {
        return false;
    }
    for (size_t i = 0; i < key.length(); ++i) {
        if (isxdigit(static_cast<unsigned char>(key.charAt(i))) == 0) {
            return false;
        }
    }
    return true;
}

void loadConfigKey() {
    s_cfgKey = configManager.secure.get(CFG_KEY_NAME, "");
    s_cfgKey.toLowerCase();
    if (!isHexKey(s_cfgKey)) {
        s_cfgKey = "";
    }
}

void loadOrCreateKey() {
    s_key = configManager.secure.get(KEY_NAME, "");
    s_key.toLowerCase();
    if (isHexKey(s_key)) {
        return;
    }
    s_key = "";
    for (size_t i = 0; i < KEY_BYTES; i += 4) {
        const uint32_t word = ESP.random();  // NOLINT(readability-static-accessed-through-instance) hardware RNG
        for (int b = 0; b < 4; ++b) {
            const uint32_t byte = (word >> (b * BITS_PER_BYTE)) & BYTE_MASK;
            if (byte < HEX_BASE) {
                s_key += '0';
            }
            s_key += String(byte, HEX);
        }
    }
    if (!configManager.secure.put(KEY_NAME, s_key.c_str())) {
        Logger::warn("Could not store the call-home device key", TAG);
    }
}

/** configuration as reported to the portal: never Wi-Fi passwords or the API token */
void fillConfig(JsonObject cfg) {
    cfg["tz_name"] = configManager.tz_name.c_str();
    cfg["timezone"] = configManager.tz_posix.c_str();
    cfg["ntp_server"] = configManager.ntp_server.c_str();
    cfg["ntp_server2"] = configManager.ntp_server2.c_str();
    cfg["pages"] = configManager.pages_mask;
    JsonArray durations = cfg["page_durations"].to<JsonArray>();
    for (const auto duration : configManager.page_durations) {
        durations.add(duration);
    }
    cfg["clock_show_seconds"] = configManager.clock_show_seconds;
    cfg["clock_blink_colon"] = configManager.clock_blink_colon;
    cfg["clock_seconds_bar"] = configManager.clock_seconds_bar;
    cfg["color_rotate_seconds"] = configManager.color_rotate_seconds;
    JsonArray colors = cfg["colors"].to<JsonArray>();
    for (const auto& style : configManager.page_styles) {
        JsonObject entry = colors.add<JsonObject>();
        std::array<char, COLOR_BUF> hex{};
        colormath::formatHexColor(style.color, hex.data(), hex.size());
        entry["mode"] = style.mode;   // NOLINT(readability-misplaced-array-index)
        entry["color"] = hex.data();  // NOLINT(readability-misplaced-array-index)
    }
    cfg["countdown_target"] = configManager.countdown_target.c_str();
    cfg["countdown_title"] = configManager.countdown_title.c_str();
    cfg["lcd_rotation"] = configManager.lcd_rotation;
    cfg["api_auth_enabled"] = configManager.api_auth_enabled;
    JsonArray nets = cfg["wifi_networks"].to<JsonArray>();
    for (const auto& net : configManager.wifiList) {
        nets.add(net.ssid.c_str());
    }
    cfg["callhome_url"] = configManager.callhome_url.c_str();
}

struct Batch {
    uint32_t firstSeq = 0;
    uint32_t endSeq = 0;
    uint32_t configHash = 0;
    bool withConfig = false;
};

void buildPayload(JsonDocument& doc, Batch& batch) {
    doc["id"] = s_id;
    doc["key"] = s_key.c_str();
    doc["boot_id"] = s_boot;
    doc["mac"] = WiFi.macAddress();
    doc["model"] = MODEL;
    doc["fw"] = PROJECT_VER_STR;
    doc["ip"] = WiFi.localIP().toString();
    doc["ssid"] = WiFi.SSID();
    doc["rssi"] = WiFi.RSSI();
    doc["uptime_s"] = millis() / MS_PER_S;
    doc["free_heap"] = ESP.getFreeHeap();               // NOLINT(readability-static-accessed-through-instance)
    doc["max_block"] = ESP.getMaxFreeBlockSize();       // NOLINT(readability-static-accessed-through-instance)
    doc["reset_reason"] = EspClass::getResetReason();
    doc["time_valid"] = time(nullptr) > VALID_TIME_EPOCH;
    doc["locate_s"] = locate::remainingSeconds();  // also tells the portal that this firmware can locate

    // remote configuration: whether the clock holds the signing key, and the result of the newest change
    JsonObject remote = doc["remote_config"].to<JsonObject>();
    remote["v"] = 1;
    remote["key"] = !s_cfgKey.isEmpty();
    remote["rev"] = std::max(s_remoteRev, configManager.remote_config_rev);
    if (!s_remoteResult.isEmpty()) {
        remote["result"] = s_remoteResult;
        remote["result_rev"] = s_resultRev;
    }

    // configuration: on the first check-in of a boot, whenever it changed and when the portal asks for it
    JsonDocument cfgDoc;
    fillConfig(cfgDoc.to<JsonObject>());
    String cfgText;
    serializeJson(cfgDoc, cfgText);
    batch.configHash = fnv1a(cfgText);
    batch.withConfig = !s_configSent || batch.configHash != s_configHash;
    if (batch.withConfig) {
        doc["config"] = cfgDoc.as<JsonObjectConst>();
    }

    // log lines: everything not sent yet that is still in the RAM buffer, oldest first
    const uint32_t total = Logger::getTotalCount();
    const uint32_t oldest = total - static_cast<uint32_t>(Logger::getLogCount());
    uint32_t first = s_sentSeq < oldest ? oldest : s_sentSeq;
    if (first > total) {
        first = total;  // log buffer was cleared
    }
    uint32_t end = total;
    if (end - first > MAX_LINES_PER_REQUEST) {
        end = first + MAX_LINES_PER_REQUEST;
    }
    batch.firstSeq = first;
    batch.endSeq = end;
    if (end > first) {
        doc["log_seq"] = first;
        JsonArray lines = doc["logs"].to<JsonArray>();
        for (uint32_t seq = first; seq < end; ++seq) {
            const char* line = Logger::getEntryBySeq(seq);
            lines.add(line != nullptr ? line : "");  // copied into the document
        }
    }
}

auto readLine(WiFiClient& client, String& line) -> bool {
    line = "";
    const uint32_t start = millis();
    while (millis() - start < TIMEOUT_MS) {
        while (client.available() > 0) {
            const int c = client.read();
            if (c == '\n') {
                line.trim();
                return true;
            }
            if (line.length() < MAX_HEADER_LINE) {
                line += static_cast<char>(c);
            }
        }
        if (client.connected() == 0 && client.available() == 0) {
            line.trim();
            return line.length() > 0;
        }
        delay(1);
    }
    return false;
}

/** one HTTP(S) request; fills status/body, returns false on a network error (message in err) */
auto post(const Url& url, JsonDocument& payload, int& status, String& body, String& err) -> bool {
    std::unique_ptr<WiFiClient> plain;
    WiFiClient* client = nullptr;
#if CALLHOME_TLS
    std::unique_ptr<BearSSL::WiFiClientSecure> tls;
    if (url.https) {
        tls = std::make_unique<BearSSL::WiFiClientSecure>();
        // Encrypted, but the server certificate is not validated: the ESP8266 has neither the RAM nor a
        // trusted clock early enough for it. The payload carries no secrets (no Wi-Fi passwords, no token).
        tls->setInsecure();
        tls->setBufferSizes(TLS_RX_BUFFER, TLS_TX_BUFFER);
        tls->setSession(&s_session);
        tls->setTimeout(TIMEOUT_MS);
        client = tls.get();
    }
#endif
    if (client == nullptr) {
        plain = std::make_unique<WiFiClient>();
        plain->setTimeout(TIMEOUT_MS);
        client = plain.get();
    }

    if (client->connect(url.host.c_str(), url.port) == 0) {
        err = url.https ? "TLS connection failed" : "connection failed";
#if CALLHOME_TLS
        if (tls) {
            std::array<char, 64> msg{};
            if (tls->getLastSSLError(msg.data(), msg.size()) != 0) {
                err += String(": ") + msg.data();
            }
        }
#endif
        return false;
    }
    s_tlsHeap = ESP.getFreeHeap();  // NOLINT(readability-static-accessed-through-instance) heap while connected

    const size_t length = measureJson(payload);
    String head;
    head.reserve(160 + url.host.length() + url.path.length());
    head += "POST ";
    head += url.path;
    head += CHECKIN_PATH;
    head += " HTTP/1.1\r\nHost: ";
    head += url.host;
    head += "\r\nUser-Agent: GruClock/";
    head += PROJECT_VER_STR;
    head += "\r\nContent-Type: application/json\r\nContent-Length: ";
    head += String(static_cast<unsigned>(length));
    head += "\r\nConnection: close\r\n\r\n";
    client->print(head);
    serializeJson(payload, *client);

    String line;
    if (!readLine(*client, line) || !line.startsWith("HTTP/")) {
        err = "no response";
        client->stop();
        return false;
    }
    status = static_cast<int>(line.substring(STATUS_CODE_OFFSET, STATUS_CODE_OFFSET + 3).toInt());

    bool chunked = false;
    while (readLine(*client, line) && line.length() > 0) {
        line.toLowerCase();
        if (line.startsWith("transfer-encoding:") && line.indexOf("chunked") >= 0) {
            chunked = true;
        }
    }

    body = "";
    size_t remaining = MAX_RESPONSE_LEN;
    if (chunked) {
        String sizeLine;
        if (readLine(*client, sizeLine)) {
            remaining = std::min(remaining, static_cast<size_t>(strtoul(sizeLine.c_str(), nullptr, HEX_BASE)));
        }
    }
    const uint32_t start = millis();
    while (body.length() < remaining && millis() - start < TIMEOUT_MS) {
        if (client->available() > 0) {
            body += static_cast<char>(client->read());
        } else if (client->connected() == 0) {
            break;
        } else {
            delay(1);
        }
    }
    client->stop();
    return true;
}

/** remember whether a not yet sent line is a warning or an error (each line is checked once) */
void scanForUrgentLines(uint32_t total) {
    if (total <= s_scannedSeq) {
        s_scannedSeq = std::min(s_scannedSeq, total);  // buffer cleared
        return;
    }
    const uint32_t oldest = total - static_cast<uint32_t>(Logger::getLogCount());
    for (uint32_t seq = std::max(s_scannedSeq, oldest); seq < total; ++seq) {
        const char* line = Logger::getEntryBySeq(seq);
        if (line != nullptr && (strstr(line, "(WARN)") != nullptr || strstr(line, "(ERROR)") != nullptr)) {
            s_urgentEnd = seq + 1;
        }
    }
    s_scannedSeq = total;
}

auto clampInterval(uint32_t value, uint32_t fallback) -> uint32_t {
    if (value == 0) {
        return fallback;
    }
    return std::max(MIN_INTERVAL_S, std::min(MAX_INTERVAL_S, value));
}

/**
 * A configuration change from the portal is signed: HMAC-SHA256 over "<device id>\n<rev>\n<data>" with the key
 * the portal sent once (the check-ins are plain HTTP, so the signature is what makes a change trustworthy).
 */
auto signatureMatches(uint32_t rev, const char* data, size_t len, const char* macHex) -> bool {
    if (strlen(macHex) != MAC_BYTES * 2) {
        return false;
    }
    br_hmac_key_context keyCtx;
    br_hmac_key_init(&keyCtx, &br_sha256_vtable, s_cfgKey.c_str(), s_cfgKey.length());
    br_hmac_context ctx;
    br_hmac_init(&ctx, &keyCtx, 0);
    br_hmac_update(&ctx, s_id, strlen(s_id));
    br_hmac_update(&ctx, "\n", 1);
    const String revText(rev);
    br_hmac_update(&ctx, revText.c_str(), revText.length());
    br_hmac_update(&ctx, "\n", 1);
    br_hmac_update(&ctx, data, len);
    std::array<uint8_t, MAC_BYTES> mac{};
    br_hmac_out(&ctx, mac.data());

    uint8_t diff = 0;  // constant time: compare every byte
    for (size_t i = 0; i < MAC_BYTES; ++i) {
        const std::array<char, 3> pair = {macHex[i * 2], macHex[(i * 2) + 1], '\0'};
        char* end = nullptr;
        const auto byte = static_cast<uint8_t>(strtoul(pair.data(), &end, HEX_BASE));
        if (end != pair.data() + 2) {
            return false;
        }
        diff |= static_cast<uint8_t>(byte ^ mac[i]);
    }
    return diff == 0;
}

void setRemoteResult(uint32_t rev, const String& result) {
    s_remoteResult = result.substring(0, MAX_RESULT_LEN);
    s_resultRev = rev;
}

/** apply a signed change of the clock settings; returns true when something was handled (report it soon) */
auto applyRemoteConfig(JsonVariantConst change) -> bool {
    const uint32_t rev = change["rev"] | 0U;
    if (rev == 0 || rev <= std::max(s_remoteRev, configManager.remote_config_rev)) {
        return false;  // handled before (or replayed): the check-in reports the newer revision
    }
    const char* data = change["data"] | "";
    const size_t len = strlen(data);
    String result;
    if (s_cfgKey.isEmpty()) {
        result = "error: no signing key";
    } else if (len == 0 || len > MAX_CONFIG_DATA || !signatureMatches(rev, data, len, change["mac"] | "")) {
        result = String("error: signature invalid (rev ") + String(rev) + ")";
    }
    if (!result.isEmpty()) {
        // not applied and the revision stays open: the portal shows the error and may send the change again
        if (result != s_remoteResult) {
            Logger::warn((String("Configuration change from the portal refused: ") + result).c_str(), TAG);
        }
        setRemoteResult(rev, result);
        return false;
    }

    JsonDocument settings;
    String error;
    int status = 0;
    if (deserializeJson(settings, data, len)) {
        error = "invalid JSON";
    } else {
        status = applyClockConfig(settings.as<JsonVariantConst>(), error, rev);
    }
    s_remoteRev = rev;  // handled: an invalid change is not tried again
    if (status >= HTTP_OK_MIN && status <= HTTP_OK_MAX) {
        setRemoteResult(rev, "ok");
        Logger::info((String("Configuration changed by the portal (rev ") + String(rev) + ")").c_str(), TAG);
    } else {
        setRemoteResult(rev, String("error: ") + error);
        Logger::warn((String("Configuration change from the portal not applied: ") + error).c_str(), TAG);
    }
    return true;
}

/**
 * Locate as the portal wants it: seconds left, 0 = off. Not signed: it only changes what the screen shows, for at
 * most an hour. A locate started on the clock itself is not ended by the portal. Returns true on a change.
 */
auto handleLocate(uint32_t seconds) -> bool {
    constexpr uint32_t TOLERANCE_S = 15;  // the portal's count and ours drift by the request time
    if (seconds == 0) {
        if (locate::active() && locate::source() == locate::Source::Portal) {
            locate::stop();
            return true;
        }
        return false;
    }
    const uint32_t remaining = locate::remainingSeconds();
    const uint32_t diff = remaining > seconds ? remaining - seconds : seconds - remaining;
    if (locate::active() && diff <= TOLERANCE_S) {
        return false;
    }
    locate::start(seconds, locate::Source::Portal);
    return true;
}

/** the portal's answer to a check-in; returns true when the clock should check in again right away */
auto handleResponse(JsonDocument& res) -> bool {
    bool followUp = false;
    if (res["send_config"] == true && s_configSent) {
        s_configSent = false;  // the portal has no (current) copy of the configuration
        followUp = true;
    }
    // the signing key is accepted once; a clock that holds one ignores any other (see forgetConfigKey)
    const char* key = res["config_key"] | "";
    if (key[0] != '\0' && s_cfgKey.isEmpty() && isHexKey(String(key))) {
        s_cfgKey = key;
        s_cfgKey.toLowerCase();
        if (!configManager.secure.put(CFG_KEY_NAME, s_cfgKey.c_str())) {
            Logger::warn("Could not store the configuration signing key", TAG);
        }
        Logger::info("Portal may now change the clock settings (signing key received)", TAG);
        followUp = true;
    }
    if (res["config_set"].is<JsonObjectConst>() && applyRemoteConfig(res["config_set"].as<JsonVariantConst>())) {
        followUp = true;
    }
    if (res["locate_s"].is<uint32_t>() && handleLocate(res["locate_s"].as<uint32_t>())) {
        followUp = true;
    }
    return followUp;
}

/** a successful check-in: take over intervals, acknowledged log lines and the portal's requests */
auto acceptResponse(const Batch& batch, const String& body) -> bool {
    if (batch.withConfig) {
        s_configHash = batch.configHash;
        s_configSent = true;
    }
    JsonDocument res;
    if (deserializeJson(res, body)) {
        s_sentSeq = batch.endSeq;
        return false;
    }
    s_intervalS = clampInterval(res["interval_s"] | 0U, DEFAULT_INTERVAL_S);
    s_logIntervalS = clampInterval(res["log_interval_s"] | 0U, DEFAULT_LOG_INTERVAL_S);
    uint32_t acked = batch.endSeq;
    if (res["ack_seq"].is<uint32_t>()) {
        const uint32_t ack = res["ack_seq"];
        if (ack >= batch.firstSeq && ack <= batch.endSeq) {
            acked = ack;
        }
    }
    s_sentSeq = acked;
    return handleResponse(res);
}

void scheduleFailure(uint32_t now) {
    s_backoffS = s_backoffS == 0 ? MIN_BACKOFF_S : std::min(MAX_BACKOFF_S, s_backoffS * 2);
    s_nextMs = now + s_backoffS * MS_PER_S;
}

void checkIn() {
    Url url;
    if (!parseUrl(configManager.callhome_url.c_str(), url)) {
        s_lastError = "invalid URL";
        s_nextMs = static_cast<uint32_t>(millis()) + MAX_BACKOFF_S * MS_PER_S;
        return;
    }

    const uint32_t heap = ESP.getFreeHeap();  // NOLINT(readability-static-accessed-through-instance)
#if CALLHOME_TLS
    const uint32_t minHeap = url.https ? MIN_FREE_HEAP_TLS : MIN_FREE_HEAP_PLAIN;
#else
    const uint32_t minHeap = MIN_FREE_HEAP_PLAIN;
#endif
    if (heap < minHeap) {
        s_lastError = String("not enough free memory (") + String(heap) + " bytes)";
        s_nextMs = static_cast<uint32_t>(millis()) + LOW_MEMORY_RETRY_S * MS_PER_S;
        return;
    }

    const uint32_t started = millis();
    s_lastAttemptMs = started;

    Batch batch;
    int status = 0;
    String body;
    String err;
    bool ok = false;
    {
        JsonDocument payload;
        buildPayload(payload, batch);
        ok = post(url, payload, status, body, err);
    }
    const uint32_t now = millis();
    s_lastDurationMs = now - started;
    s_lastHttp = status;

    const bool wasOk = s_lastOk;
    const bool hadResult = s_haveResult;
    s_haveResult = true;

    if (ok && status >= HTTP_OK_MIN && status <= HTTP_OK_MAX) {
        const bool followUp = acceptResponse(batch, body);
        s_lastOk = true;
        s_lastOkMs = now;
        s_lastError = "";
        s_okCount++;
        s_backoffS = 0;
        s_nextMs = followUp ? static_cast<uint32_t>(millis()) + FOLLOW_UP_DELAY_MS : now + s_intervalS * MS_PER_S;
        if (!wasOk) {
            Logger::info((String("Reporting to ") + url.host + " (" + String(s_lastDurationMs) + " ms, heap " +
                          String(s_tlsHeap) + ")")
                             .c_str(),
                         TAG);
        }
        return;
    }

    s_lastOk = false;
    s_failCount++;
    s_lastError = ok ? String("HTTP ") + String(status) : err;
    if (status == HTTP_FORBIDDEN) {
        s_lastError += " (device key refused: remove the device in the portal to register it again)";
    }
    scheduleFailure(now);
    if (wasOk || !hadResult) {
        Logger::warn((String("Call-home failed: ") + s_lastError).c_str(), TAG);
    }
}

}  // namespace

void begin() {
    snprintf(s_id, sizeof s_id, "gc-%06x", ESP.getChipId());  // NOLINT(readability-static-accessed-through-instance)
    snprintf(s_boot, sizeof s_boot, "%08x", ESP.random());    // NOLINT(readability-static-accessed-through-instance)
    loadOrCreateKey();
    loadConfigKey();
    s_nextMs = millis() + FIRST_DELAY_MS;
    s_started = true;
    if (!configManager.callhome_url.empty()) {
        Logger::info((String("Call-home enabled: ") + configManager.callhome_url.c_str() + " as " + s_id).c_str(), TAG);
    }
}

void requestNow() {
    s_backoffS = 0;
    s_configSent = false;
    s_lastOk = false;
    s_haveResult = false;
    s_nextMs = millis() + REQUEST_NOW_DELAY_MS;
}

void loop() {
    if (!s_started || configManager.callhome_url.empty()) {
        return;
    }
    if (wifiManager == nullptr || !WiFiManager::isConnected() || wifiManager->isApMode() || safeupdate::active()) {
        return;
    }
    const uint32_t now = millis();
    bool due = static_cast<int32_t>(now - s_nextMs) >= 0;
    // INFO lines ride along with the regular check-in. Warnings and errors are sent sooner (after the log
    // interval), and so is a nearly full RAM buffer, unless we are backing off after an error.
    const uint32_t total = Logger::getTotalCount();
    scanForUrgentLines(total);
    if (!due && s_backoffS == 0 && s_lastOk && total > s_sentSeq &&
        (s_urgentEnd > s_sentSeq || total - s_sentSeq >= PENDING_LINES_FLUSH) &&
        now - s_lastAttemptMs >= s_logIntervalS * MS_PER_S) {
        due = true;
    }
    if (due) {
        checkIn();
    }
}

auto isValidUrl(const char* url) -> bool {
    if (url == nullptr || url[0] == '\0') {
        return true;
    }
    if (strlen(url) > MAX_CALLHOME_URL_LEN) {
        return false;
    }
    for (const char* p = url; *p != '\0'; ++p) {
        if (static_cast<unsigned char>(*p) <= ' ' || *p == 0x7F || *p == '?' || *p == '#') {
            return false;
        }
    }
    Url parsed;
    return parseUrl(url, parsed);
}

void fillStatus(JsonDocument& doc) {
    const uint32_t now = millis();
    doc["enabled"] = !configManager.callhome_url.empty();
    doc["url"] = configManager.callhome_url.c_str();
    doc["device_id"] = s_id;
    doc["ok"] = s_lastOk;
    doc["attempted"] = s_haveResult;
    doc["last_http"] = s_lastHttp;
    doc["last_error"] = s_lastError;
    doc["last_attempt_s_ago"] = s_haveResult ? static_cast<int32_t>((now - s_lastAttemptMs) / MS_PER_S) : -1;
    doc["last_ok_s_ago"] = s_lastOkMs != 0 ? static_cast<int32_t>((now - s_lastOkMs) / MS_PER_S) : -1;
    doc["next_in_s"] = static_cast<int32_t>(s_nextMs - now) / static_cast<int32_t>(MS_PER_S);
    doc["ok_count"] = s_okCount;
    doc["fail_count"] = s_failCount;
    doc["last_duration_ms"] = s_lastDurationMs;
    doc["heap_during_request"] = s_tlsHeap;
    doc["interval_s"] = s_intervalS;
    doc["log_interval_s"] = s_logIntervalS;
    doc["pending_lines"] = Logger::getTotalCount() - s_sentSeq;
    doc["remote_config_key"] = !s_cfgKey.isEmpty();
    doc["remote_config_rev"] = std::max(s_remoteRev, configManager.remote_config_rev);
    doc["remote_config_result"] = s_remoteResult;
}

auto deviceId() -> const char* { return s_id; }

void forgetConfigKey() {
    if (!s_cfgKey.isEmpty() || configManager.secure.has(CFG_KEY_NAME)) {
        configManager.secure.remove(CFG_KEY_NAME);
        Logger::info("Configuration signing key removed (portal changed)", TAG);
    }
    s_cfgKey = "";
    s_remoteResult = "";
}

}  // namespace callhome

// NOLINTEND(readability-misplaced-array-index,readability-identifier-length,modernize-avoid-c-arrays,readability-magic-numbers)
