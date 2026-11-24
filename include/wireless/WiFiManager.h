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

#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <ESP8266WiFi.h>
#include <Arduino.h>
#include <ArduinoJson.h>

class WiFiManager {
   public:
    // GruClock: station networks come from configManager.wifiList (priority order, top first)
    WiFiManager(const char* apSsid, const char* apPass);
    void begin();
    // Reconnects in the background: lost station connection, or periodic retry while in AP mode.
    void loop();
    bool startStationMode();
    bool startAccessPointMode();
    bool isApMode() const;
    IPAddress getIP() const;
    static void scanNetworks(JsonArray& out);
    bool connectToNetwork(const char* ssid, const char* pass, uint32_t timeoutMs = 10000);
    // Tries the known networks: visible ones in priority order first, then the rest (hidden SSIDs).
    bool connectKnownNetworks();
    static bool isConnected();
    static String getConnectedSSID();

   private:
    const char* _apSsid;
    const char* _apPass;
    bool _apMode = false;
    unsigned long _lastAttemptMs = 0;
    unsigned long _disconnectedSinceMs = 0;
    uint8_t _failedRetries = 0;
    static bool waitForConnection(uint32_t timeoutMs);
};

#endif  // WIFI_MANAGER_H
