// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GeekMagic Open Firmware
 * Copyright (C) 2026 Times-Z
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <ArduinoJson.h>
#include <array>
#include <LittleFS.h>

#include <Logger.h>
#include "config/ConfigManager.h"
#include "config/SecureStorage.h"
#include "clock/ColorMath.h"

ConfigManager::ConfigManager(const char* filename) : filename(filename), secure() {}

static constexpr const char* WIFI_LIST_KEY = "wifi_list";
static constexpr size_t HEX_COLOR_BUF = 8;  // "#RRGGBB" + NUL

static auto copyIfValid(JsonDocument& doc, const char* key, std::string& target, size_t maxLen, bool allowEmpty)
    -> void {
    if (!doc[key].is<const char*>()) {
        return;
    }
    const char* value = doc[key];
    const size_t len = strlen(value);
    if (len > maxLen || (!allowEmpty && len == 0)) {
        Logger::warn((String("Ignoring invalid config value for ") + key).c_str(), "ConfigManager");
        return;
    }
    target = value;
}

/**
 * @brief GruClock: the fleet portal moved from LEGACY_CALLHOME_HOST to DEFAULT_CALLHOME_URL. A URL that points to
 * the old host (http or https, any path) is replaced in RAM; the next save() writes it to /config.json.
 */
static auto migrateCallHomeUrl(std::string& url) -> void {
    for (const char* scheme : {"http://", "https://"}) {
        const std::string prefix = std::string(scheme) + LEGACY_CALLHOME_HOST;
        if (url.compare(0, prefix.size(), prefix) == 0 &&
            (url.size() == prefix.size() || url[prefix.size()] == '/' || url[prefix.size()] == ':')) {
            Logger::info((String("Call-home portal moved to ") + DEFAULT_CALLHOME_URL).c_str(), "ConfigManager");
            url = DEFAULT_CALLHOME_URL;
            return;
        }
    }
}

/**
 * @brief GruClock: read clock/page/countdown settings, keeping defaults for missing or invalid values
 */
static auto loadClockSettings(JsonDocument& doc, ConfigManager& cfg) -> void {
    copyIfValid(doc, "ntp_server", cfg.ntp_server, MAX_NTP_LEN, false);
    copyIfValid(doc, "ntp_server2", cfg.ntp_server2, MAX_NTP_LEN, true);
    copyIfValid(doc, "timezone", cfg.tz_posix, MAX_TZ_LEN, false);
    copyIfValid(doc, "tz_name", cfg.tz_name, MAX_TZ_NAME_LEN, true);
    copyIfValid(doc, "countdown_target", cfg.countdown_target, MAX_TZ_LEN, true);
    copyIfValid(doc, "countdown_title", cfg.countdown_title, MAX_TITLE_LEN, true);
    copyIfValid(doc, "callhome_url", cfg.callhome_url, MAX_CALLHOME_URL_LEN, true);
    migrateCallHomeUrl(cfg.callhome_url);

    if (doc["page_seconds"].is<int>()) {
        const int seconds = doc["page_seconds"];
        if (seconds >= MIN_PAGE_SECONDS && seconds <= MAX_PAGE_SECONDS) {
            cfg.page_seconds = static_cast<uint16_t>(seconds);
            for (auto& duration : cfg.page_durations) {
                duration = cfg.page_seconds;  // old configs: one value for every page
            }
        }
    }
    if (doc["page_durations"].is<JsonArrayConst>()) {
        size_t idx = 0;
        for (JsonVariantConst value : doc["page_durations"].as<JsonArrayConst>()) {
            if (idx >= PAGE_COUNT) {
                break;
            }
            if (value.is<int>() && value.as<int>() >= MIN_PAGE_SECONDS && value.as<int>() <= MAX_PAGE_SECONDS) {
                cfg.page_durations[idx] = static_cast<uint16_t>(value.as<int>());
            }
            ++idx;
        }
    }
    if (doc["clock_show_seconds"].is<bool>()) {
        cfg.clock_show_seconds = doc["clock_show_seconds"];
    }
    if (doc["clock_blink_colon"].is<bool>()) {
        cfg.clock_blink_colon = doc["clock_blink_colon"];
    }
    if (doc["clock_seconds_bar"].is<bool>()) {
        cfg.clock_seconds_bar = doc["clock_seconds_bar"];
    }
    if (doc["color_rotate_seconds"].is<int>()) {
        const int seconds = doc["color_rotate_seconds"];
        if (seconds >= colormath::MIN_ROTATE_SECONDS && seconds <= colormath::MAX_ROTATE_SECONDS) {
            cfg.color_rotate_seconds = static_cast<uint16_t>(seconds);
        }
    }
    if (doc["colors"].is<JsonArrayConst>()) {
        size_t idx = 0;
        for (JsonVariantConst entry : doc["colors"].as<JsonArrayConst>()) {
            if (idx >= PAGE_COUNT) {
                break;
            }
            const int mode = entry["mode"] | 0;
            uint32_t rgb = 0;
            if (mode >= 0 && mode <= 2 && colormath::parseHexColor(entry["color"] | "", rgb)) {
                cfg.page_styles[idx].mode = static_cast<uint8_t>(mode);
                cfg.page_styles[idx].color = rgb;
            }
            ++idx;
        }
    }
    if (doc["api_auth"].is<bool>()) {
        cfg.api_auth_enabled = doc["api_auth"];
    }
    if (doc["remote_rev"].is<uint32_t>()) {
        cfg.remote_config_rev = doc["remote_rev"];
    }
    if (doc["pages"].is<int>()) {
        const int mask = doc["pages"];
        if ((mask & ALL_PAGES_MASK) != 0) {
            cfg.pages_mask = static_cast<uint8_t>(mask & ALL_PAGES_MASK);
        }
    }
}

/**
 * @brief GruClock: load the prioritised Wi-Fi list from SecureStorage, migrating the legacy single network
 */
static auto loadWifiList(ConfigManager& cfg) -> void {
    cfg.wifiList.clear();
    const String raw = cfg.secure.get(WIFI_LIST_KEY, "");
    if (raw.length() > 0) {
        JsonDocument listDoc;
        if (!deserializeJson(listDoc, raw) && listDoc.is<JsonArray>()) {
            for (JsonObject entry : listDoc.as<JsonArray>()) {
                const char* ssid = entry["s"] | "";
                const char* pass = entry["p"] | "";
                if (strlen(ssid) == 0 || strlen(ssid) > MAX_SSID_LEN || cfg.wifiList.size() >= MAX_WIFI_NETWORKS) {
                    continue;
                }
                cfg.wifiList.push_back({ssid, pass});
            }
        } else {
            Logger::warn("Stored Wi-Fi list is invalid, ignoring it", "ConfigManager");
        }
    }

    if (cfg.wifiList.empty()) {
        const String legacySsid = cfg.secure.get("wifi_ssid", "");
        if (legacySsid.length() > 0 && legacySsid.length() <= MAX_SSID_LEN) {
            cfg.wifiList.push_back({legacySsid.c_str(), cfg.secure.get("wifi_password", "").c_str()});
            Logger::info("Migrated single Wi-Fi network into the Wi-Fi list", "ConfigManager");
            cfg.saveWifiList();
        }
    }
}

auto ConfigManager::saveWifiList() -> bool {  // NOLINT(readability-convert-member-functions-to-static)
    JsonDocument listDoc;
    JsonArray arr = listDoc.to<JsonArray>();
    for (const auto& cred : wifiList) {
        JsonObject entry = arr.add<JsonObject>();
        entry["s"] = cred.ssid.c_str();
        entry["p"] = cred.password.c_str();
    }
    String serialized;
    serializeJson(listDoc, serialized);

    const String previous = secure.get(WIFI_LIST_KEY, "[]");
    if (!secure.put(WIFI_LIST_KEY, serialized.c_str())) {
        Logger::error("Failed to store Wi-Fi list (too large?), keeping the previous one", "ConfigManager");
        secure.put(WIFI_LIST_KEY, previous.c_str());  // restore the in-memory document
        return false;
    }

    // keep the legacy single-network fields in sync with the top entry
    ssid = wifiList.empty() ? "" : wifiList.front().ssid;
    password = wifiList.empty() ? "" : wifiList.front().password;
    secure.put("wifi_ssid", ssid.c_str());
    secure.put("wifi_password", password.c_str());
    return true;
}

auto ConfigManager::upsertWifi(const char* newSsid, const char* newPassword) -> bool {
    if (newSsid == nullptr || strlen(newSsid) == 0 || strlen(newSsid) > MAX_SSID_LEN) {
        return false;
    }
    for (auto& cred : wifiList) {
        if (cred.ssid == newSsid) {
            cred.password = newPassword != nullptr ? newPassword : "";
            return saveWifiList();
        }
    }
    if (wifiList.size() >= MAX_WIFI_NETWORKS) {
        return false;
    }
    wifiList.insert(wifiList.begin(), {newSsid, newPassword != nullptr ? newPassword : ""});
    return saveWifiList();
}

/**
 * @brief Loads the configuration from a file stored in SPIFFS
 *
 * @return true if the configuration was successfully loaded and parsed false otherwise
 */
auto ConfigManager::load() -> bool {
    loadAttempted = true;

    // GruClock: the EEPROM sector holding the Wi-Fi list is erased and rewritten on every change; a power
    // cut in that moment loses it. A copy lives in LittleFS (power-loss safe): restore from it if the
    // EEPROM could not be read, otherwise make sure the copy exists.
    const bool fsMounted = LittleFS.begin();
    if (fsMounted) {
        secure.enableBackup(SECURE_BACKUP_PATH);
        if (secure.loadFailed()) {
            if (secure.restoreFromBackup()) {
                Logger::warn("Wi-Fi list / API token restored from the LittleFS backup", "ConfigManager");
            }
        } else {
            secure.syncBackup();
        }
    }

    // GruClock: secrets live in SecureStorage, so load them even if /config.json is missing or broken
    this->api_token = secure.get("api_token", "").c_str();
    loadWifiList(*this);
    this->ssid = wifiList.empty() ? "" : wifiList.front().ssid;
    this->password = wifiList.empty() ? "" : wifiList.front().password;

    if (!fsMounted) {
        Logger::error("Failed to mount LittleFS", "ConfigManager");
        return false;
    }

    File file = LittleFS.open(filename.c_str(), "r");
    if (!file) {
        Logger::error("Failed to open config file", "ConfigManager");
        return false;
    }

    size_t size = file.size();
    if (size == 0) {
        Logger::warn("Config file is empty", "ConfigManager");
        file.close();
        return false;
    }

    std::unique_ptr<char[]> buf(new char[size + 1]);
    file.readBytes(buf.get(), size);
    buf[size] = '\0';
    file.close();

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, buf.get());
    if (error) {
        Logger::error(("Failed to parse config file : " + String(error.c_str())).c_str(), "ConfigManager");
        return false;
    }

    String ssid = doc["wifi_ssid"] | "";
    String password = doc["wifi_password"] | "";
    String api_token = doc["api_token"] | "";
    String ntp_server_cfg = doc["ntp_server"] | "";

    // GruClock: the original GeekMagic firmware keeps its Wi-Fi in this same file as {"a": ssid, "p": password}.
    // Right after the first OTA from stock the stock filesystem is still in place, so take that network over:
    // the clock then joins the same Wi-Fi again instead of opening its own access point, and the filesystem
    // image can be uploaded over the home network. save() below rewrites the file without the stock keys.
    if (ssid.length() == 0 && doc["a"].is<const char*>()) {
        ssid = doc["a"] | "";
        password = doc["p"] | "";
        if (ssid.length() != 0) {
            Logger::info("Taking over the Wi-Fi network of the original firmware", "ConfigManager");
        }
    }

    this->lcd_rotation = doc["lcd_rotation"] | lcd_rotation;

    // GruClock: always load NTP/time zone/page/countdown settings (upstream only read ntp_server
    // during the Wi-Fi migration, so a configured NTP server was lost after a reboot)
    loadClockSettings(doc, *this);

    String nvs_ssid = secure.get("wifi_ssid", "");
    String nvs_password = secure.get("wifi_password", "");
    String nvs_api_token = secure.get("api_token", "");

    if ((ssid.length() != 0 && nvs_ssid.length() == 0) || (password.length() != 0 && nvs_password.length() == 0)) {
        secure.put("wifi_ssid", ssid.c_str());
        secure.put("wifi_password", password.c_str());

        this->ssid = secure.get("wifi_ssid").c_str();
        this->password = secure.get("wifi_password").c_str();

        if (ntp_server_cfg.length() != 0) {
            this->ntp_server = ntp_server_cfg.c_str();
        }

        // Ensure we delete the wifi credentials from the json config after migrating
        ConfigManager::save();

        Logger::info("WiFi credentials migrated to SecureStorage", "ConfigManager");
    } else {
        this->ssid = secure.get("wifi_ssid").c_str();
        this->password = secure.get("wifi_password").c_str();
    }

    // GruClock: a network migrated from config.json above also goes into the prioritised list
    if (wifiList.empty() && !this->ssid.empty()) {
        upsertWifi(this->ssid.c_str(), this->password.c_str());
    }

    if (api_token.length() != 0 && nvs_api_token.length() == 0) {
        secure.put("api_token", api_token.c_str());
        this->api_token = secure.get("api_token").c_str();

        // Ensure we delete the api token from the json config after migrating
        ConfigManager::save();

        Logger::info("API token migrated to SecureStorage", "ConfigManager");
    } else {
        this->api_token = secure.get("api_token").c_str();
    }

    return true;
}

/**
 * @brief Retrieves the current Wi-Fi SSID
 *
 * @return The SSID as a c style string
 */
auto ConfigManager::getSSID() const -> const char* { return ssid.c_str(); }

/**
 * @brief Retrieves the current Wi-Fi password
 *
 * @return The password as a c style string
 */
auto ConfigManager::getPassword() const -> const char* { return password.c_str(); }

/**
 * @brief Retrieves the current API token
 *
 * @return The API token as a c style string
 */
auto ConfigManager::getApiToken() const -> const char* { return api_token.c_str(); }

/**
 * @brief Retrieves the LCD rotation setting
 *
 * @return The rotation of the LCD
 */
auto ConfigManager::getLCDRotation() const -> uint8_t { return lcd_rotation; }

/**
 * @brief Set LCD rotation in memory
 *
 * @param newRotation Rotation value in range [0, 7]
 *
 * @return void
 */
auto ConfigManager::setLCDRotation(uint8_t newRotation) -> void { lcd_rotation = newRotation; }

/**
 * @brief Set WiFi credentials in memory
 * @param newSsid The SSID
 * @param newPassword The password
 *
 * @return void
 */
auto ConfigManager::setWiFi(const char* newSsid, const char* newPassword) -> void {
    if (newSsid != nullptr) {
        ssid = newSsid;
    }
    if (newPassword != nullptr) {
        password = newPassword;
    }
}
/**
 * @brief Set WiFi credentials in memory
 * @param newSsid The SSID
 * @param newPassword The password
 *
 * @return void
 */
auto ConfigManager::setApiToken(const char* newApiToken) -> void {
    if (newApiToken != nullptr) {
        api_token = newApiToken;
    }
}

/**
 * @brief Save the current configuration to the file
 *
 * @param clearWifiCreds If true wifi credentials will be cleared from json config
 *
 * @return true if the configuration was successfully saved false otherwise
 */
auto ConfigManager::save() -> bool {
    if (!LittleFS.begin()) {
        Logger::error("Failed to mount LittleFS", "ConfigManager");

        return false;
    }

    File file = LittleFS.open(filename.c_str(), "w");

    if (!file) {
        Logger::error("Failed to open config file for writing", "ConfigManager");

        return false;
    }

    JsonDocument doc;

    secure.put("wifi_ssid", this->getSSID());
    secure.put("wifi_password", this->getPassword());
    // GruClock: persist a changed API token (upstream only kept it in RAM, it reverted after a reboot)
    if (!api_token.empty() && secure.get("api_token", "") != api_token.c_str()) {
        secure.put("api_token", api_token.c_str());
    }

    doc["lcd_rotation"] = lcd_rotation;
    if (!this->ntp_server.empty()) {
        doc["ntp_server"] = this->ntp_server.c_str();
    }
    doc["ntp_server2"] = ntp_server2.c_str();
    doc["timezone"] = tz_posix.c_str();
    doc["tz_name"] = tz_name.c_str();
    doc["page_seconds"] = page_seconds;
    JsonArray durations = doc["page_durations"].to<JsonArray>();
    for (const auto duration : page_durations) {
        durations.add(duration);
    }
    doc["clock_show_seconds"] = clock_show_seconds;
    doc["clock_blink_colon"] = clock_blink_colon;
    doc["clock_seconds_bar"] = clock_seconds_bar;
    doc["color_rotate_seconds"] = color_rotate_seconds;
    JsonArray colors = doc["colors"].to<JsonArray>();
    for (const auto& style : page_styles) {
        JsonObject entry = colors.add<JsonObject>();
        std::array<char, HEX_COLOR_BUF> hex{};
        colormath::formatHexColor(style.color, hex.data(), hex.size());
        entry["mode"] = style.mode;      // NOLINT(readability-misplaced-array-index)
        entry["color"] = hex.data();     // NOLINT(readability-misplaced-array-index)
    }
    doc["pages"] = pages_mask;
    doc["countdown_target"] = countdown_target.c_str();
    doc["countdown_title"] = countdown_title.c_str();
    doc["callhome_url"] = callhome_url.c_str();
    doc["api_auth"] = api_auth_enabled;
    doc["remote_rev"] = remote_config_rev;

    if (serializeJson(doc, file) == 0) {
        Logger::error("Failed to write config file", "ConfigManager");
        file.close();

        return false;
    }

    file.close();
    Logger::info("Configuration saved", "ConfigManager");

    return true;
}
