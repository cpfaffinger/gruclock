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

#ifndef SECURE_STORAGE_H
#define SECURE_STORAGE_H

#include <Arduino.h>
#include <ArduinoJson.h>
#include <initializer_list>
#include <vector>

class SecureStorage {
   public:
    SecureStorage(size_t eepromSize = 2048);
    bool begin();
    bool put(const char* key, const char* value);
    bool remove(const char* key);
    // Removes several keys with a single EEPROM commit.
    bool remove(std::initializer_list<const char*> keys);
    bool has(const char* key);
    String get(const char* key, const char* defaultValue = nullptr);

    // Set the public salt (should be called before begin())
    static void setSalt(const String& salt);

    // GruClock: mirror of the EEPROM content in a LittleFS file (call once LittleFS is mounted).
    // Every change of the EEPROM content is written to the backup as well.
    void enableBackup(const char* path);
    // Writes the backup if it is missing (never while the EEPROM content is unreadable).
    bool syncBackup();
    // If the EEPROM could not be read at boot, take the missing keys over from the backup.
    bool restoreFromBackup();
    // True while the EEPROM content could not be read at boot and nothing valid was written since.
    bool loadFailed() const { return _loadFailed; }

   private:
    size_t _eepromSize;
    bool loadToMemory();
    bool flushToEEPROM();
    bool encodeImage(std::vector<uint8_t>& image) const;
    static bool decodeImage(const uint8_t* image, size_t size, JsonDocument& out);
    bool writeBackup(const std::vector<uint8_t>& image);
    JsonDocument _doc;
    bool _ready = false;
    bool _loadFailed = false;
    const char* _backupPath = nullptr;
};

#endif  // SECURE_STORAGE_H
