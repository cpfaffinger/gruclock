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

#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include <ArduinoJson.h>
#include "config/SecureStorage.h"
#include <string>
#include <vector>
#include <cstdint>
#include <SPI.h>

// GruClock defaults
static constexpr const char* DEFAULT_TZ_NAME = "Europe/Vienna";
static constexpr const char* DEFAULT_TZ_POSIX = "CET-1CEST,M3.5.0,M10.5.0/3";
static constexpr const char* DEFAULT_NTP_SERVER_1 = "at.pool.ntp.org";
static constexpr const char* DEFAULT_NTP_SERVER_2 = "pool.ntp.org";
static constexpr const char* DEFAULT_COUNTDOWN_TITLE = "Neue Lage";
// GruClock: fleet portal the clocks report to unless the user sets another one or switches it off ("")
static constexpr const char* DEFAULT_CALLHOME_URL = "http://gruclock-admin.gleesh.net";
// earlier address of that portal; a stored URL on this host is moved to DEFAULT_CALLHOME_URL when loading
static constexpr const char* LEGACY_CALLHOME_HOST = "gruclock.ogb.net";
static constexpr uint16_t DEFAULT_PAGE_SECONDS = 10;
static constexpr uint16_t MIN_PAGE_SECONDS = 3;
static constexpr uint16_t MAX_PAGE_SECONDS = 3600;
static constexpr uint8_t PAGE_COUNT = 3;
static constexpr uint8_t ALL_PAGES_MASK = 0x07;
static constexpr size_t MAX_WIFI_NETWORKS = 5;
static constexpr size_t MAX_SSID_LEN = 32;
static constexpr size_t MIN_WIFI_PASS_LEN = 8;
static constexpr size_t MAX_WIFI_PASS_LEN = 63;
static constexpr size_t MAX_TZ_LEN = 63;
static constexpr size_t MAX_TZ_NAME_LEN = 40;
static constexpr size_t MAX_NTP_LEN = 63;
static constexpr size_t MAX_TITLE_LEN = 24;  // UTF-8 bytes
static constexpr size_t MAX_TOKEN_LEN = 64;
static constexpr size_t MAX_CALLHOME_URL_LEN = 120;
// GruClock: LittleFS copy of the SecureStorage EEPROM content (not below /web, so never served)
static constexpr const char* SECURE_BACKUP_PATH = "/nvs.bak";

struct PageStyle {
    uint8_t mode = 0;          // colormath::ColorMode: 0 fixed, 1 seconds gradient, 2 rotating
    uint32_t color = 0xFFFFFF; // fixed color 0xRRGGBB
};

struct WifiCredential {
    std::string ssid;
    std::string password;
};

// LCD configuration defaults for hellocubic lite
static constexpr int16_t LCD_W = 240;
static constexpr int16_t LCD_H = 240;
static constexpr uint8_t LCD_ROTATION = 0;  // GruClock: SmallTV Ultra (4 = HelloCubic mirror)
static constexpr int8_t LCD_MOSI_GPIO = 13;
static constexpr int8_t LCD_SCK_GPIO = 14;
static constexpr int8_t LCD_DC_GPIO = 0;
static constexpr int8_t LCD_RST_GPIO = 2;
static constexpr uint8_t LCD_SPI_MODE = SPI_MODE3;
static constexpr uint32_t LCD_SPI_HZ = 40000000;
static constexpr int8_t LCD_BACKLIGHT_GPIO = 5;
static constexpr bool LCD_BACKLIGHT_ACTIVE_LOW = true;

class ConfigManager {
   public:
    ConfigManager(const char* filename = "/config.json");
    bool load();
    bool save();
    void setWiFi(const char* newSsid, const char* newPassword);
    const char* getSSID() const;
    const char* getPassword() const;
    const char* getApiToken() const;
    void setApiToken(const char* newApiToken);
    uint8_t getLCDRotation() const;
    void setLCDRotation(uint8_t newRotation);
    uint32_t getLCDSpiHz() const;

   public:
    uint8_t getLCDRotationSafe() const { return lcd_rotation; }
    std::string ssid;
    std::string password;
    std::string api_token;
    std::string filename;
    SecureStorage secure;
    uint8_t lcd_rotation = 0;  // GruClock: SmallTV Ultra
    std::string ntp_server = DEFAULT_NTP_SERVER_1;

    const char* getNtpServer() const { return ntp_server.c_str(); }
    void setNtpServer(const char* s) {
        if (s) ntp_server = s;
    }

    // GruClock: clock / pages / countdown settings (stored in /config.json)
    std::string ntp_server2 = DEFAULT_NTP_SERVER_2;
    std::string tz_name = DEFAULT_TZ_NAME;
    std::string tz_posix = DEFAULT_TZ_POSIX;
    uint16_t page_seconds = DEFAULT_PAGE_SECONDS;  // legacy single value, kept for old configs / API clients
    uint16_t page_durations[PAGE_COUNT] = {DEFAULT_PAGE_SECONDS, DEFAULT_PAGE_SECONDS, DEFAULT_PAGE_SECONDS};
    bool clock_show_seconds = true;
    bool clock_blink_colon = false;
    bool clock_seconds_bar = true;  // bar around the screen edge while the seconds are hidden
    PageStyle page_styles[PAGE_COUNT];
    uint16_t color_rotate_seconds = 60;
    uint8_t pages_mask = ALL_PAGES_MASK;
    std::string countdown_target;  // local time "YYYY-MM-DDTHH:MM", empty = not set
    std::string countdown_title = DEFAULT_COUNTDOWN_TITLE;
    // GruClock: API token protection is optional and OFF by default (enable it in the web UI)
    bool api_auth_enabled = false;
    // GruClock: call-home portal, empty = off. Stored in /config.json; a config without the key gets the default.
    std::string callhome_url = DEFAULT_CALLHOME_URL;
    // GruClock: revision of the last configuration change applied from the call-home portal (replay protection)
    uint32_t remote_config_rev = 0;
    // GruClock: true once load() ran (normal boot). Rescue mode never loads the config, so it must not
    // write the in-RAM defaults back to /config.json.
    bool loadAttempted = false;

    // GruClock: Wi-Fi networks in priority order (stored in SecureStorage as "wifi_list")
    std::vector<WifiCredential> wifiList;
    bool saveWifiList();
    // Adds or updates a network; new networks are inserted at the top. Returns false if the list is full.
    bool upsertWifi(const char* newSsid, const char* newPassword);
};

#endif  // CONFIG_MANAGER_H
