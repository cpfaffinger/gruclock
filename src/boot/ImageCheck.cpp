// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - validation of uploaded firmware / filesystem images (see include/boot/ImageCheck.h).
 */

// GruClock: display layout coordinates, bit masks, RGB565 values and ArduinoJson key access are clearer
// inline; these style-only rules are disabled for this file. All bugprone-* checks stay active.
// NOLINTBEGIN(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-misplaced-array-index,modernize-use-auto,readability-function-cognitive-complexity,modernize-raw-string-literal)

#include "boot/ImageCheck.h"

#include <cstring>

namespace imagecheck {

// Must stay unique and must never be removed by the linker.
__attribute__((used)) const char GRUCLOCK_IMAGE_MARKER[] = "GRUCLOCK-IMAGE:SmallTV-Ultra:ESP8266:4M3M";

// Identification strings found in every original GeekMagic SmallTV-Ultra firmware (V9.0.40, V9.0.50 checked).
static constexpr const char* STOCK_MODEL = "SmallTV-Ultra";
static constexpr const char* STOCK_VERSION_PREFIX = "Ultra-V9";

static constexpr uint8_t ESP_IMAGE_MAGIC = 0xE9;
static constexpr uint8_t FLASH_SIZE_4MB = 0x4;  // high nibble of header byte 3
static constexpr uint32_t APP_IMAGE_OFFSET = 0x1000;
static constexpr uint32_t LFS_DISK_VERSION_MAJOR = 2;
static constexpr size_t LFS_SUPERBLOCK_STRUCT_BYTES = 12;
static constexpr int MAX_SEGMENTS = 16;

auto verdictText(Verdict v) -> const char* {
    switch (v) {
        case Verdict::Ok: return "ok";
        case Verdict::TooShort: return "file too short";
        case Verdict::BadMagic: return "not an ESP8266 firmware image";
        case Verdict::WrongFlashSize: return "firmware is not built for 4 MB flash";
        case Verdict::BadAppHeader: return "not an Arduino ESP8266 firmware image";
        case Verdict::TooLarge: return "firmware too large";
        case Verdict::UnknownFirmware: return "not a GruClock or original SmallTV-Ultra firmware";
        case Verdict::BadFsMagic: return "not a LittleFS filesystem image";
        case Verdict::WrongFsGeometry: return "filesystem image has the wrong size/layout for this device";
        case Verdict::Truncated: return "firmware file is incomplete (truncated)";
        case Verdict::TrailingData: return "firmware file has extra data after the image";
        case Verdict::BadSegments: return "firmware image has an invalid segment table";
    }
    return "unknown";
}

auto checkFirmwareHeader(const uint8_t* data, size_t len) -> Verdict {
    if (data == nullptr || len < FW_HEADER_BYTES) {
        return Verdict::TooShort;
    }
    if (data[0] != ESP_IMAGE_MAGIC) {
        return Verdict::BadMagic;
    }
    if ((data[3] >> 4) != FLASH_SIZE_4MB) {
        return Verdict::WrongFlashSize;
    }
    return Verdict::Ok;
}

static auto readLe32(const uint8_t* p) -> uint32_t {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

auto checkFilesystemHeader(const uint8_t* data, size_t len) -> Verdict {
    if (data == nullptr || len < FS_HEADER_BYTES) {
        return Verdict::TooShort;
    }
    // LittleFS v2 metadata block: revision (4) + tag (4) + "littlefs" (8) + tag (4) + superblock struct
    const size_t limit = FS_HEADER_BYTES - 8 - 4 - LFS_SUPERBLOCK_STRUCT_BYTES;
    for (size_t i = 0; i <= limit; ++i) {
        if (memcmp(data + i, "littlefs", 8) != 0) {
            continue;
        }
        const uint8_t* sb = data + i + 8 + 4;
        const uint32_t version = readLe32(sb);
        const uint32_t blockSize = readLe32(sb + 4);
        const uint32_t blockCount = readLe32(sb + 8);
        if ((version >> 16) != LFS_DISK_VERSION_MAJOR || blockSize != FS_BLOCK_SIZE || blockCount != FS_BLOCK_COUNT) {
            return Verdict::WrongFsGeometry;
        }
        return Verdict::Ok;
    }
    return Verdict::BadFsMagic;
}

void FirmwareScanner::reset() { *this = FirmwareScanner(); }

void FirmwareScanner::add(const uint8_t* data, size_t len) {
    if (data == nullptr || len == 0) {
        return;
    }
    const char* markers[MARKER_COUNT] = {GRUCLOCK_IMAGE_MARKER, STOCK_MODEL, STOCK_VERSION_PREFIX};

    // header bytes, application image magic at 0x1000 and its segment table (to detect truncated files)
    for (size_t i = 0; i < len; ++i) {
        const uint64_t pos = _offset + i;
        if (pos < sizeof(_head)) {
            _head[pos] = data[i];
        }
        if (pos == APP_IMAGE_OFFSET) {
            _appMagic = data[i];
        } else if (pos == APP_IMAGE_OFFSET + 1) {
            _segCount = data[i];
            if (_segCount == 0 || _segCount > MAX_SEGMENTS) {
                _segError = true;
            }
        }
        if (_segError || _segCount <= 0 || _segSeen >= _segCount) {
            if (pos > APP_IMAGE_OFFSET + 1 && (_segError || _segSeen >= _segCount)) {
                break;  // nothing left to parse in this image
            }
            continue;
        }
        if (pos < _nextHdr) {
            // inside segment data: jump to the next header (or the end of this chunk)
            const uint64_t skip = _nextHdr - pos - 1;
            i += static_cast<size_t>(skip < (len - 1 - i) ? skip : (len - 1 - i));
            continue;
        }
        const auto idx = static_cast<size_t>(pos - _nextHdr);  // 0..7
        _hdr[idx] = data[i];
        if (idx == sizeof(_hdr) - 1) {
            const uint32_t segLen = static_cast<uint32_t>(_hdr[4]) | (static_cast<uint32_t>(_hdr[5]) << 8) |
                                    (static_cast<uint32_t>(_hdr[6]) << 16) | (static_cast<uint32_t>(_hdr[7]) << 24);
            if (segLen > MAX_FIRMWARE_SIZE) {
                _segError = true;
                continue;
            }
            _nextHdr += sizeof(_hdr) + segLen;
            ++_segSeen;
            if (_segSeen == _segCount) {
                // elf2bin: header + segments + 1 checksum byte, padded to 16 bytes (checksum is the last byte)
                const uint64_t rel = _nextHdr - APP_IMAGE_OFFSET + 1;
                _expectedEnd = APP_IMAGE_OFFSET + ((rel + 15) & ~static_cast<uint64_t>(15));
            }
        }
    }

    // marker search across chunk boundaries: carry (last bytes of the previous data) + new data, in slices
    static constexpr size_t SLICE = 128;
    uint8_t window[CARRY_MAX + SLICE];
    size_t done = 0;
    while (done < len) {
        const size_t n = (len - done) < SLICE ? (len - done) : SLICE;
        memcpy(window, _carry, _carryLen);
        memcpy(window + _carryLen, data + done, n);
        const size_t wlen = _carryLen + n;
        for (size_t m = 0; m < MARKER_COUNT; ++m) {
            if (_found[m]) {
                continue;
            }
            const size_t mlen = strlen(markers[m]);
            for (size_t i = 0; i + mlen <= wlen; ++i) {
                if (window[i] == static_cast<uint8_t>(markers[m][0]) && memcmp(window + i, markers[m], mlen) == 0) {
                    _found[m] = true;
                    break;
                }
            }
        }
        _carryLen = wlen < CARRY_MAX ? wlen : CARRY_MAX;
        memcpy(_carry, window + (wlen - _carryLen), _carryLen);
        done += n;
    }
    _offset += len;
}

auto FirmwareScanner::verdict() const -> Verdict {
    const Verdict header = checkFirmwareHeader(_head, _offset < sizeof(_head) ? static_cast<size_t>(_offset) : sizeof(_head));
    if (header != Verdict::Ok) {
        return header;
    }
    if (_appMagic != ESP_IMAGE_MAGIC) {
        return _offset <= APP_IMAGE_OFFSET ? Verdict::TooShort : Verdict::BadAppHeader;
    }
    if (_offset > MAX_FIRMWARE_SIZE) {
        return Verdict::TooLarge;
    }
    if (_segError) {
        return Verdict::BadSegments;
    }
    if (_expectedEnd == 0 || _offset < _expectedEnd) {
        return Verdict::Truncated;
    }
    if (_offset > _expectedEnd) {
        return Verdict::TrailingData;
    }
    if (!hasGruClockMarker() && !isStockUltra()) {
        return Verdict::UnknownFirmware;
    }
    return Verdict::Ok;
}

}  // namespace imagecheck

// NOLINTEND(readability-magic-numbers,readability-identifier-length,modernize-avoid-c-arrays,readability-misplaced-array-index,modernize-use-auto,readability-function-cognitive-complexity,modernize-raw-string-literal)
