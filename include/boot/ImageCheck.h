// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GruClock - validation of uploaded firmware / filesystem images before they are activated.
 *
 * Pure C++ (no Arduino) so it is unit tested on the host against the real images (test/host).
 *
 * Firmware images are accepted only if they are ESP8266 Arduino images for 4 MB flash AND contain either
 * the GruClock image marker or the identification strings of the original GeekMagic SmallTV-Ultra
 * firmware (so going back to stock stays possible). Filesystem images must be LittleFS v2 with exactly
 * the geometry of this device; this is checked on the first chunk, before anything is written.
 */

#ifndef GRUCLOCK_IMAGE_CHECK_H
#define GRUCLOCK_IMAGE_CHECK_H

#include <cstddef>
#include <cstdint>

namespace imagecheck {

// Embedded in every GruClock firmware image (see ImageCheck.cpp, kept with __attribute__((used))).
extern const char GRUCLOCK_IMAGE_MARKER[];

static constexpr uint32_t FS_BLOCK_SIZE = 8192;
static constexpr uint32_t FS_BLOCK_COUNT = 381;  // 0x2FA000 / 8192 (eagle.flash.4m3m.ld)
static constexpr uint32_t MAX_FIRMWARE_SIZE = 0x100000 - 0x1000;
static constexpr size_t FS_HEADER_BYTES = 64;      // bytes of block 0 needed for the early filesystem check
static constexpr size_t FW_HEADER_BYTES = 4;       // bytes needed for the early firmware check

enum class Verdict : uint8_t {
    Ok,
    TooShort,
    BadMagic,          // not an ESP8266 image (first byte != 0xE9)
    WrongFlashSize,    // image header is not for 4 MB flash
    BadAppHeader,      // no second-stage application image at 0x1000 (not an Arduino ESP8266 image)
    TooLarge,          // does not fit the sketch area
    UnknownFirmware,   // neither GruClock nor original SmallTV-Ultra firmware
    BadFsMagic,        // not a LittleFS image
    WrongFsGeometry,   // LittleFS with a different block size / block count / version
    Truncated,         // image ends before its last segment / checksum (incomplete file)
    TrailingData,      // extra bytes after the image (not a plain firmware .bin)
    BadSegments,       // implausible segment table
};

auto verdictText(Verdict v) -> const char*;

// Early checks on the first bytes of an upload (len may be larger than needed).
auto checkFirmwareHeader(const uint8_t* data, size_t len) -> Verdict;
auto checkFilesystemHeader(const uint8_t* data, size_t len) -> Verdict;

// Streaming scanner for a complete firmware image (feed all chunks in order, any chunk sizes).
class FirmwareScanner {
   public:
    void reset();
    void add(const uint8_t* data, size_t len);
    auto verdict() const -> Verdict;
    auto size() const -> uint64_t { return _offset; }
    auto hasGruClockMarker() const -> bool { return _found[0]; }
    auto isStockUltra() const -> bool { return _found[1] && _found[2]; }

   private:
    static constexpr size_t MARKER_COUNT = 3;
    static constexpr size_t CARRY_MAX = 63;
    uint64_t _offset = 0;
    uint8_t _head[4] = {0, 0, 0, 0};
    int _appMagic = -1;  // byte at 0x1000, -1 = not seen yet
    bool _found[MARKER_COUNT] = {false, false, false};
    uint8_t _carry[CARRY_MAX] = {};
    size_t _carryLen = 0;
    // segment table of the application image at 0x1000 (parsed while streaming)
    int _segCount = -1;
    int _segSeen = 0;
    uint64_t _nextHdr = 0x1008;
    uint8_t _hdr[8] = {};
    uint64_t _expectedEnd = 0;  // 0 = not known yet
    bool _segError = false;
};

}  // namespace imagecheck

#endif  // GRUCLOCK_IMAGE_CHECK_H
