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

#include <array>
#include <memory>
#include <vector>
#include <EEPROM.h>
#include <LittleFS.h>
#include <Logger.h>
#include <ESP8266WiFi.h>
#include <user_interface.h>
#include <BearSSLHelpers.h>

#include "config/SecureStorage.h"

static const std::array<uint8_t, 4> NVS_MAGIC = {{'N', 'V', 'S', '1'}};
static constexpr uint8_t LEN_SHIFT = 8;
static constexpr uint8_t LEN_HIGH_IDX = 4;
static constexpr uint8_t LEN_LOW_IDX = 5;
static constexpr uint8_t LEN_MASK = 0xFF;
static constexpr size_t KEY_LEN = 32;
static constexpr size_t HEADER_SIZE = 6;  // 4 bytes magic + 2 bytes length

static String kvSalt;

/**
 * @brief Set the public salt used in key derivation
 *
 * @param salt The public salt string
 */
void SecureStorage::setSalt(const String& salt) { kvSalt = salt; }

/**
 * @brief Derive the obfuscation key from device-unique parameters and public salt
 *
 * @param out32 Output buffer for the 32-byte derived key
 *
 * @returns void
 */
static void deriveKey(uint8_t* out32) {
    String mac = WiFi.macAddress();
    uint32_t chip = system_get_chip_id();

    String input = mac + String(chip) + kvSalt;

    br_sha256_context ctx;
    br_sha256_init(&ctx);
    br_sha256_update(&ctx, (const unsigned char*)input.c_str(), input.length());
    br_sha256_out(&ctx, out32);
}

SecureStorage::SecureStorage(size_t eepromSize) : _eepromSize(eepromSize), _doc() {}

/**
 * @brief Initialize the EEPROM-backed NVS and load any existing data
 *
 * GruClock: if the stored data cannot be read, the EEPROM is NOT overwritten with an empty document any more.
 * The ESP8266 EEPROM is one flash sector that is erased and rewritten on every commit; a power cut during
 * that window leaves it empty or corrupt. Writing an empty document right away destroyed whatever was
 * left and made the Wi-Fi list unrecoverable. Now the storage starts empty in RAM, remembers that the load
 * failed, and ConfigManager restores the content from the LittleFS backup (see restoreFromBackup()).
 *
 * @return true on success false on failure
 */
auto SecureStorage::begin() -> bool {
    Logger::info("EEPROM init start", "SecureStorage");

    EEPROM.begin(static_cast<int>(_eepromSize));

    if (!loadToMemory()) {
        Logger::warn("No readable NVS data found, starting with empty storage", "SecureStorage");
        _doc.clear();
        _loadFailed = true;
    }

    _ready = true;

    return true;
}

/**
 * @brief Decode an NVS image (4 bytes magic + 2 bytes length + XOR-obfuscated JSON) into a document
 *
 * @param image Pointer to the image
 * @param size Number of bytes available in the image
 * @param out Target document
 * @return true if the image was valid and parsed
 */
auto SecureStorage::decodeImage(const uint8_t* image, size_t size, JsonDocument& out) -> bool {
    if (size <= HEADER_SIZE) {
        return false;
    }

    for (size_t i = 0; i < NVS_MAGIC.size(); ++i) {
        if (image[i] != NVS_MAGIC[i]) {
            Logger::warn("NVS magic not found", "SecureStorage");
            return false;
        }
    }

    const uint16_t len = (static_cast<uint16_t>(image[LEN_HIGH_IDX]) << LEN_SHIFT) |
                         static_cast<uint16_t>(image[LEN_LOW_IDX]);

    if (len == 0 || len > size - HEADER_SIZE) {
        Logger::warn("Invalid NVS length", "SecureStorage");
        return false;
    }

    std::unique_ptr<char[]> buf(new char[len + 1]);
    std::array<uint8_t, KEY_LEN> key;
    deriveKey(key.data());
    for (uint16_t i = 0; i < len; ++i) {
        buf[i] = static_cast<char>(image[HEADER_SIZE + i] ^ key[static_cast<size_t>(i) % KEY_LEN]);
    }
    buf[len] = '\0';

    DeserializationError err = deserializeJson(out, buf.get());
    if (err || !out.is<JsonObject>()) {
        Logger::warn(String("Failed to parse NVS JSON: " + String(err.c_str())).c_str(), "SecureStorage");
        out.clear();
        return false;
    }

    return true;
}

/**
 * @brief Serialize the in-memory document into an NVS image (header + obfuscated JSON)
 *
 * @param image Output buffer
 * @return true if the document fits into the EEPROM
 */
auto SecureStorage::encodeImage(std::vector<uint8_t>& image) const -> bool {
    const size_t payloadMax = _eepromSize - HEADER_SIZE;

    String out;
    out.reserve(static_cast<int>(payloadMax));
    const size_t written = serializeJson(_doc, out);

    if (written == 0 || written > payloadMax) {
        Logger::error("Serialized NVS too large for EEPROM", "SecureStorage");
        return false;
    }

    const auto len = static_cast<uint16_t>(written);
    image.assign(HEADER_SIZE + len, 0);
    for (size_t i = 0; i < NVS_MAGIC.size(); ++i) {
        image[i] = NVS_MAGIC[i];
    }
    image[LEN_HIGH_IDX] = static_cast<uint8_t>((len >> LEN_SHIFT) & LEN_MASK);
    image[LEN_LOW_IDX] = static_cast<uint8_t>(len & LEN_MASK);

    std::array<uint8_t, KEY_LEN> key;
    deriveKey(key.data());
    for (uint16_t i = 0; i < len; ++i) {
        image[HEADER_SIZE + i] = static_cast<uint8_t>(out.charAt(i)) ^ key[static_cast<size_t>(i) % KEY_LEN];
    }

    return true;
}

/**
 * @brief Load and de-obfuscate the EEPROM content into memory
 *
 * @return true if valid data was loaded
 */
auto SecureStorage::loadToMemory() -> bool {  // NOLINT(readability-make-member-function-const) fills _doc
    if (_eepromSize <= HEADER_SIZE) {
        return false;
    }

    if (!decodeImage(EEPROM.getConstDataPtr(), _eepromSize, _doc)) {
        _doc.clear();
        return false;
    }

    Logger::info("NVS data loaded from EEPROM", "SecureStorage");

    return true;
}

/**
 * @brief Write the in-memory document to the EEPROM (and the LittleFS backup when enabled)
 *
 * The EEPROM sector is only erased and rewritten when the content really changed.
 */
auto SecureStorage::flushToEEPROM() -> bool {
    std::vector<uint8_t> image;
    if (!encodeImage(image)) {
        return false;
    }

    bool changed = false;
    for (size_t i = 0; i < image.size(); ++i) {
        if (EEPROM.read(static_cast<int>(i)) != image[i]) {
            changed = true;
            EEPROM.write(static_cast<int>(i), image[i]);
        }
    }

    if (changed) {
        if (!EEPROM.commit()) {
            Logger::error("EEPROM commit failed", "SecureStorage");
            return false;
        }
        Logger::info(("NVS commit success size " + String(image.size() - HEADER_SIZE)).c_str(), "SecureStorage");
        _loadFailed = false;  // the EEPROM holds valid data again
    }

    if (_backupPath != nullptr && (changed || !LittleFS.exists(_backupPath))) {
        writeBackup(image);
    }

    return true;
}

/**
 * @brief Atomically write the NVS image to the LittleFS backup file (write temp file, then rename)
 */
auto SecureStorage::writeBackup(const std::vector<uint8_t>& image) -> bool {
    if (_backupPath == nullptr) {
        return false;
    }

    const String tmpPath = String(_backupPath) + ".tmp";
    File file = LittleFS.open(tmpPath, "w");  // fails while LittleFS is unmounted (e.g. during an FS update)
    if (!file) {
        Logger::warn("Could not write NVS backup", "SecureStorage");
        return false;
    }
    const size_t written = file.write(image.data(), image.size());
    file.close();

    if (written != image.size() || !LittleFS.rename(tmpPath, _backupPath)) {
        LittleFS.remove(tmpPath);
        Logger::warn("Could not write NVS backup", "SecureStorage");
        return false;
    }

    Logger::info("NVS backup updated", "SecureStorage");
    return true;
}

auto SecureStorage::enableBackup(const char* path) -> void { _backupPath = path; }

auto SecureStorage::syncBackup() -> bool {
    if (!_ready && !begin()) {
        return false;
    }
    if (_backupPath == nullptr || _loadFailed) {
        return false;  // never replace a good backup with the content of an unreadable EEPROM
    }
    return flushToEEPROM();  // EEPROM unchanged -> only (re)writes the backup if it is missing
}

/**
 * @brief Restore keys from the LittleFS backup after the EEPROM content was lost
 *
 * Only runs when the EEPROM could not be read at boot. Keys that exist in RAM (written since boot) win,
 * keys only present in the backup are taken over. The result is written back to the EEPROM in one commit.
 *
 * @return true if at least one key was restored
 */
auto SecureStorage::restoreFromBackup() -> bool {
    if (!_ready && !begin()) {
        return false;
    }
    if (!_loadFailed || _backupPath == nullptr) {
        return false;
    }

    File file = LittleFS.open(_backupPath, "r");
    if (!file) {
        Logger::warn("EEPROM data lost and no NVS backup available", "SecureStorage");
        return false;
    }
    const size_t size = file.size();
    if (size <= HEADER_SIZE || size > _eepromSize) {
        file.close();
        Logger::warn("NVS backup has an invalid size", "SecureStorage");
        return false;
    }
    std::vector<uint8_t> image(size);
    const size_t got = file.read(image.data(), size);
    file.close();

    JsonDocument backup;
    if (got != size || !decodeImage(image.data(), size, backup)) {
        Logger::warn("NVS backup is unreadable", "SecureStorage");
        return false;
    }

    size_t restored = 0;
    for (JsonPairConst kv : backup.as<JsonObjectConst>()) {
        if (_doc[kv.key()].isNull()) {
            _doc[kv.key()] = kv.value();
            ++restored;
        }
    }
    if (restored == 0) {
        return false;
    }

    if (!flushToEEPROM()) {
        Logger::error("Restored NVS data could not be written to the EEPROM", "SecureStorage");
        // keep the restored values in RAM: the device can still connect until the next reboot
    }
    _loadFailed = false;
    Logger::warn(("NVS data restored from backup (" + String(restored) + " keys)").c_str(), "SecureStorage");
    return true;
}

/**
 * @brief Store a key/value pair and persist to EEPROM
 *
 * @param key The key to store
 * @param value The value to store
 * @return true on success false on failure
 */
auto SecureStorage::put(const char* key, const char* value) -> bool {
    if (!_ready) {
        if (!begin()) {
            Logger::error("SecureStorage not initialized", "SecureStorage");
            return false;
        };
    }

    // GruClock: keep the in-memory document in sync with the EEPROM. If the new value does not fit, restore
    // the previous one; otherwise every later put() (token, Wi-Fi) would fail until reboot.
    const bool hadKey = !_doc[key].isNull();
    const String previous = hadKey ? String(static_cast<const char*>(_doc[key] | "")) : String();
    _doc[key] = value;

    if (flushToEEPROM()) {
        return true;
    }
    if (!hadKey) {
        _doc.remove(key);
        return false;
    }
    _doc[key] = previous;
    return false;
}

/**
 * @brief Remove a key from storage and persist
 *
 * @param key The key to remove
 * @return true on success false on failure
 */
auto SecureStorage::remove(const char* key) -> bool { return remove({key}); }

/**
 * @brief Remove several keys with a single EEPROM commit
 */
auto SecureStorage::remove(std::initializer_list<const char*> keys) -> bool {
    if (!_ready) {
        if (!begin()) {
            return false;
        }
    }

    bool any = false;
    for (const char* key : keys) {
        if (!_doc[key].isNull()) {
            _doc.remove(key);
            any = true;
        }
    }

    return !any || flushToEEPROM();
}

auto SecureStorage::has(const char* key) -> bool {
    if (!_ready && !begin()) {
        return false;
    }
    return !_doc[key].isNull();
}

/**
 * @brief Retrieve a value from storage
 *
 * @param key The key to retrieve
 * @param defaultValue The default value to return if key is not found
 * @return The value associated with the key, or defaultValue if not found
 */
auto SecureStorage::get(const char* key, const char* defaultValue) -> String {
    if (!_ready) {
        if (!begin()) {
            return defaultValue != nullptr ? String(defaultValue) : String();
        }
    }

    if (_doc[key].isNull()) {
        return defaultValue != nullptr ? String(defaultValue) : String();
    }

    const char* valuePtr = _doc[key];

    return valuePtr != nullptr ? String(valuePtr) : (defaultValue != nullptr ? String(defaultValue) : String());
}
