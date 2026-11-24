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
#include <Logger.h>

#include "wireless/WiFiManager.h"
#include "display/DisplayManager.h"
#include "config/ConfigManager.h"

extern ConfigManager configManager;

static constexpr uint32_t KNOWN_NET_TIMEOUT_MS = 10000;
static constexpr uint32_t HIDDEN_NET_TIMEOUT_MS = 8000;
static constexpr uint32_t CONNECT_POLL_MS = 250;
static constexpr unsigned long STA_LOST_GRACE_MS = 30000UL;    // let the SDK auto-reconnect first
static constexpr unsigned long STA_RETRY_INTERVAL_MS = 120000UL;
static constexpr unsigned long AP_RETRY_INTERVAL_MS = 300000UL;
static constexpr uint8_t STA_RETRIES_BEFORE_AP = 3;

static constexpr int LOADING_BAR_TEXT_X = 20;
static constexpr int LOADING_BAR_TEXT_Y = 60;
static constexpr int LOADING_BAR_Y = 110;

/**
 * @brief Maximum number of attempts to connect to a wifi network
 */

/**
 * @brief Delay in milliseconds between wifi connection attempts
 */
static constexpr uint32_t CONNECTION_DELAY_MS = 500;

/**
 * @brief WifiManager constructor
 *
 * @param staSsid The SSID for the WiFi station mode
 * @param staPass The password for the WiFi station mode
 * @param apSsid The SSID for the WiFi access point mode
 * @param apPass The password for the WiFi access point mode
 */
WiFiManager::WiFiManager(const char* apSsid, const char* apPass) : _apSsid(apSsid), _apPass(apPass) {}

auto WiFiManager::begin() -> void {
    ESP8266WiFiClass::persistent(false);  // GruClock: credentials live in SecureStorage, avoid SDK flash writes
    WiFi.setAutoReconnect(true);

    if (!startStationMode()) {
        startAccessPointMode();
    }
    _lastAttemptMs = millis();

    Logger::info("Wifi active", "WiFiManager");
    Logger::info(String("Mode : " + String(_apMode ? "AP" : "STA")).c_str(), "WiFiManager");
    Logger::info(String("SSID : " + String(_apMode ? String(_apSsid) : WiFiManager::getConnectedSSID())).c_str(), "WiFiManager");
    Logger::info(String("IP   : " + getIP().toString()).c_str(), "WiFiManager");
}

auto WiFiManager::startStationMode() -> bool { return connectKnownNetworks(); }

auto WiFiManager::waitForConnection(uint32_t timeoutMs) -> bool {
    const unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
        delay(CONNECT_POLL_MS);
    }
    return WiFi.status() == WL_CONNECTED;
}

/**
 * @brief GruClock: connect to the first reachable network of the prioritised list
 *
 * Visible networks are tried in list order first; networks that did not show up in the scan
 * (possibly hidden SSIDs) are tried afterwards with a shorter timeout.
 */
auto WiFiManager::connectKnownNetworks() -> bool {
    const std::vector<WifiCredential> networks = configManager.wifiList;  // copy: list may change via API
    if (networks.empty()) {
        Logger::warn("No Wi-Fi networks configured", "WiFiManager");
        return false;
    }

    WiFi.mode(WIFI_STA);
    WiFi.disconnect();

    const int8_t found = WiFi.scanNetworks();  // < 0 = scan failed
    std::vector<bool> visible(networks.size(), found <= 0);  // scan failed -> treat all as visible
    for (size_t idx = 0; idx < networks.size(); ++idx) {
        for (int8_t i = 0; i < found && !visible[idx]; ++i) {
            if (WiFi.SSID(i) == networks[idx].ssid.c_str()) {
                visible[idx] = true;
            }
        }
    }
    WiFi.scanDelete();

    for (int pass = 0; pass < 2; ++pass) {
        const bool wantVisible = pass == 0;
        for (size_t idx = 0; idx < networks.size(); ++idx) {
            if (visible[idx] != wantVisible) {
                continue;
            }
            Logger::info((String("Trying Wi-Fi #") + String(idx + 1) + ": " + networks[idx].ssid.c_str()).c_str(),
                         "WiFiManager");
            WiFi.begin(networks[idx].ssid.c_str(), networks[idx].password.c_str());
            if (waitForConnection(wantVisible ? KNOWN_NET_TIMEOUT_MS : HIDDEN_NET_TIMEOUT_MS)) {
                _apMode = false;
                _disconnectedSinceMs = 0;
                Logger::info((String("Connected to ") + networks[idx].ssid.c_str() + ", IP " +
                              WiFi.localIP().toString())
                                 .c_str(),
                             "WiFiManager");
                return true;
            }
            WiFi.disconnect();
        }
    }
    Logger::warn("None of the configured Wi-Fi networks could be joined", "WiFiManager");
    return false;
}

/**
 * @brief GruClock: background reconnect
 *  - station mode: if the connection is lost for 30 s, re-run the prioritised list (every 2 min)
 *  - AP mode: every 5 min, if nobody is connected to the AP, try the known networks again
 */
auto WiFiManager::loop() -> void {
    const unsigned long now = millis();

    if (_apMode) {
        if (!configManager.wifiList.empty() && WiFi.softAPgetStationNum() == 0 &&
            now - _lastAttemptMs >= AP_RETRY_INTERVAL_MS) {
            _lastAttemptMs = now;
            Logger::info("AP mode: retrying known Wi-Fi networks", "WiFiManager");
            if (!connectKnownNetworks()) {
                startAccessPointMode();
            } else {
                _failedRetries = 0;
            }
        }
        return;
    }

    if (WiFi.status() == WL_CONNECTED) {
        _disconnectedSinceMs = 0;
        return;
    }
    if (_disconnectedSinceMs == 0) {
        _disconnectedSinceMs = now == 0 ? 1 : now;
        return;
    }
    if (now - _disconnectedSinceMs >= STA_LOST_GRACE_MS && now - _lastAttemptMs >= STA_RETRY_INTERVAL_MS) {
        _lastAttemptMs = now;
        Logger::warn("Wi-Fi connection lost, trying the known networks", "WiFiManager");
        if (connectKnownNetworks()) {
            _failedRetries = 0;
            return;
        }
        ++_failedRetries;
        // GruClock: never stay unreachable - after a few failed rounds open the own access point
        // (192.168.4.1 with /update); AP mode keeps retrying the known networks every 5 minutes.
        if (_failedRetries >= STA_RETRIES_BEFORE_AP) {
            Logger::warn("Known Wi-Fi networks unreachable, starting access point", "WiFiManager");
            _failedRetries = 0;
            _disconnectedSinceMs = 0;
            startAccessPointMode();
        }
    }
}

void WiFiManager::scanNetworks(JsonArray& out) {
    Logger::info("Scanning WiFi networks...", "WiFiManager");

    int8_t networks = WiFi.scanNetworks();

    Logger::info(String("Found networks: " + String(networks)).c_str(), "WiFiManager");

    for (int i = 0; i < networks; ++i) {
        JsonObject obj = out.add<JsonObject>();

        auto rssiVal = static_cast<int>(WiFi.RSSI(i));

        obj["ssid"] = WiFi.SSID(i);                             // NOLINT(readability-misplaced-array-index)
        obj["rssi"] = rssiVal;                                  // NOLINT(readability-misplaced-array-index)
        obj["enc"] = static_cast<int>(WiFi.encryptionType(i));  // NOLINT(readability-misplaced-array-index)
    }
}

auto WiFiManager::connectToNetwork(const char* ssid, const char* pass, uint32_t timeoutMs) -> bool {
    Logger::info(String("Connecting to " + String(ssid)).c_str(), "WiFiManager");

    constexpr int total_steps = 2;
    int step = 0;

    DisplayManager::clearScreen();
    DisplayManager::drawTextWrapped(LOADING_BAR_TEXT_X, LOADING_BAR_TEXT_Y, "Wifi connecting...", 2, LCD_WHITE,
                                    LCD_BLACK, true);
    DisplayManager::drawLoadingBar(static_cast<float>(step) / static_cast<float>(total_steps), LOADING_BAR_Y);

    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, pass);

    uint32_t start = millis();

    while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
        delay(CONNECTION_DELAY_MS);
        DisplayManager::drawLoadingBar(static_cast<float>(step) / static_cast<float>(total_steps), LOADING_BAR_Y);
    }

    step++;

    if (WiFi.status() == WL_CONNECTED) {
        _apMode = false;

        Logger::info(String("Connected: " + WiFi.localIP().toString()).c_str(), "WiFiManager");
        DisplayManager::drawTextWrapped(LOADING_BAR_TEXT_X, LOADING_BAR_TEXT_Y, "Connected !", 2, LCD_WHITE, LCD_BLACK,
                                        true);
        DisplayManager::drawTextWrapped(LOADING_BAR_TEXT_X, LOADING_BAR_TEXT_Y + ONE_LINE_SPACE,
                                        "IP: " + WiFi.localIP().toString(), 2, LCD_WHITE, LCD_BLACK, true);

        DisplayManager::drawLoadingBar(1.0F, LOADING_BAR_Y);

        return true;
    }

    DisplayManager::drawTextWrapped(LOADING_BAR_TEXT_X, LOADING_BAR_TEXT_Y, "Failed to connect!", 2, LCD_WHITE,
                                    LCD_BLACK, true);
    Logger::warn("Failed to connect to WiFi", "WiFiManager");

    DisplayManager::drawLoadingBar(1.0F, LOADING_BAR_Y);

    // GruClock: fall back to the known networks before giving up and opening the access point
    if (!connectKnownNetworks()) {
        startAccessPointMode();
    }

    return false;
}

auto WiFiManager::isConnected() -> bool { return WiFi.status() == WL_CONNECTED; }

auto WiFiManager::getConnectedSSID() -> String { return WiFi.SSID(); }

/**
 * @brief Starts the WiFi Access Point (AP) mode
 *
 * @return true Always returns true to indicate the AP mode was started
 */
auto WiFiManager::startAccessPointMode() -> bool {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(_apSsid, _apPass);

    _apMode = true;

    return true;
}

auto WiFiManager::isApMode() const -> bool { return _apMode; }

auto WiFiManager::getIP() const -> IPAddress { return _apMode ? WiFi.softAPIP() : WiFi.localIP(); }
