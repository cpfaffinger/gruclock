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


#include "ntp/NTPClient.h"

#include <ctime>
#include <cstring>
#include <array>
#include <coredecls.h>
#include <lwip/apps/sntp.h>
#include <Logger.h>
#include <wireless/WiFiManager.h>
#include "config/ConfigManager.h"
#include "clock/TimeMath.h"

extern ConfigManager configManager;

static constexpr const char* TAG = "NTPClient";
static constexpr size_t SERVER_BUF_SIZE = 64U;
static constexpr size_t STATUS_BUFFER_SIZE = 64U;
static constexpr unsigned long SYNC_NOW_TIMEOUT_MS = 6000UL;
static constexpr unsigned long SYNC_NOW_POLL_MS = 100UL;
static constexpr int TM_YEAR_BASE = 1900;

// SNTP keeps pointers to the server names, so they live in static buffers owned by this module.
static std::array<char, SERVER_BUF_SIZE> s_server1{};
static std::array<char, SERVER_BUF_SIZE> s_server2{};

// Written from the settimeofday callback (lwIP context): plain values only, no allocations.
static volatile time_t s_lastSync = 0;
static volatile uint32_t s_syncCount = 0;

NTPClient::NTPClient() = default;

/**
 * @brief Register the sync callback and start SNTP with the configured time zone and servers
 */
void NTPClient::begin(uint32_t syncIntervalSeconds, uint8_t maxRetries) {
    _syncIntervalSeconds = syncIntervalSeconds;
    _maxRetries = maxRetries;

    settimeofday_cb([](bool fromSntp) {
        if (fromSntp) {
            s_lastSync = time(nullptr);
            s_syncCount = s_syncCount + 1;
        }
    });

    applyConfig();
    _wasConnected = WiFiManager::isConnected();
    Logger::info("NTP client initialized (background SNTP)", TAG);
}

/**
 * @brief Apply time zone and NTP servers from the configuration and (re)start SNTP
 */
void NTPClient::applyConfig() {  // NOLINT(readability-convert-member-functions-to-static)
    sntp_stop();

    const char* srv1 = configManager.ntp_server.empty() ? DEFAULT_NTP_SERVER_1 : configManager.ntp_server.c_str();
    const char* srv2 = configManager.ntp_server2.c_str();
    strncpy(s_server1.data(), srv1, s_server1.size() - 1);
    s_server1.back() = '\0';
    strncpy(s_server2.data(), srv2, s_server2.size() - 1);
    s_server2.back() = '\0';

    const char* tzPosix = configManager.tz_posix.empty() ? DEFAULT_TZ_POSIX : configManager.tz_posix.c_str();
    const bool haveSecond = s_server2[0] != '\0' && strcmp(s_server1.data(), s_server2.data()) != 0;

    configTime(tzPosix, s_server1.data(), haveSecond ? s_server2.data() : nullptr, nullptr);

    Logger::info((String("Time zone ") + tzPosix + ", NTP " + s_server1.data() +
                  (haveSecond ? String(", ") + s_server2.data() : String("")))
                     .c_str(),
                 TAG);
}

/**
 * @brief Restart SNTP when the network comes back and no valid time is known yet
 */
void NTPClient::loop() {
    const bool connected = WiFiManager::isConnected();
    if (connected && !_wasConnected && !timeValid()) {
        applyConfig();
    }
    _wasConnected = connected;
}

auto NTPClient::syncNow() -> bool {
    if (!WiFiManager::isConnected()) {
        Logger::warn("Manual NTP sync requested but network is unavailable", TAG);
        return false;
    }

    const uint32_t before = s_syncCount;
    applyConfig();

    const unsigned long start = millis();
    while (s_syncCount == before && (millis() - start) < SYNC_NOW_TIMEOUT_MS) {
        delay(SYNC_NOW_POLL_MS);
    }

    const bool synced = s_syncCount != before;
    if (synced) {
        Logger::info(lastStatus().c_str(), TAG);
    } else {
        Logger::warn("Manual NTP sync timed out (SNTP keeps retrying in the background)", TAG);
    }
    return synced;
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
auto NTPClient::lastSyncOk() const -> bool { return s_syncCount > 0; }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
auto NTPClient::lastSyncTime() const -> time_t { return s_lastSync; }

auto NTPClient::lastStatus() const -> String {  // NOLINT(readability-convert-member-functions-to-static)
    if (s_syncCount == 0) {
        return WiFiManager::isConnected() ? "waiting for first sync" : "network unavailable";
    }
    std::array<char, STATUS_BUFFER_SIZE> buf{};
    const time_t last = s_lastSync;
    struct tm tmInfo {};
    localtime_r(&last, &tmInfo);
    snprintf(buf.data(), buf.size(), "Synced: %04d-%02d-%02d %02d:%02d:%02d", tmInfo.tm_year + TM_YEAR_BASE,
             tmInfo.tm_mon + 1, tmInfo.tm_mday, tmInfo.tm_hour, tmInfo.tm_min, tmInfo.tm_sec);
    return {buf.data()};
}

auto NTPClient::timeValid() -> bool { return static_cast<int64_t>(time(nullptr)) > timemath::MIN_VALID_EPOCH; }
