// SPDX-License-Identifier: GPL-3.0-or-later
// GruClock host tests for include/boot/ImageCheck.h against the REAL images.
// Usage: test_imagecheck <gruclock-firmware.bin> <stock-firmware.bin> <gruclock-littlefs.bin>
//                        <stock-restore-littlefs.bin> <littlefs-wrong-size.bin>

#include "boot/ImageCheck.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace imagecheck;

static int g_fail = 0;
static int g_pass = 0;

#define CHECK_V(expr, expected)                                                                        \
    do {                                                                                               \
        Verdict _v = (expr);                                                                           \
        if (_v == (expected)) {                                                                        \
            ++g_pass;                                                                                  \
        } else {                                                                                       \
            ++g_fail;                                                                                  \
            std::printf("FAIL %s:%d  %s -> '%s', expected '%s'\n", __FILE__, __LINE__, #expr,          \
                        verdictText(_v), verdictText(expected));                                       \
        }                                                                                              \
    } while (0)

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (cond) {                                                       \
            ++g_pass;                                                     \
        } else {                                                          \
            ++g_fail;                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                 \
    } while (0)

static std::vector<uint8_t> readFile(const char* path) {
    std::vector<uint8_t> data;
    FILE* f = std::fopen(path, "rb");
    if (f == nullptr) {
        std::printf("cannot open %s\n", path);
        std::exit(2);
    }
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + n);
    std::fclose(f);
    return data;
}

// Feed like the web server does (2048-byte chunks) or with odd chunk sizes.
static Verdict scan(const std::vector<uint8_t>& img, size_t chunk, FirmwareScanner* out = nullptr) {
    FirmwareScanner s;
    for (size_t off = 0; off < img.size(); off += chunk) {
        size_t n = img.size() - off < chunk ? img.size() - off : chunk;
        s.add(img.data() + off, n);
    }
    if (out) *out = s;
    return s.verdict();
}

static void blank(std::vector<uint8_t>& img, const char* needle) {
    size_t len = std::strlen(needle);
    for (size_t i = 0; i + len <= img.size(); ++i) {
        if (std::memcmp(img.data() + i, needle, len) == 0) std::memset(img.data() + i, 'x', len);
    }
}

int main(int argc, char** argv) {
    if (argc != 6) {
        std::printf("usage: %s gruclock.bin stock.bin gruclock-fs.bin stock-fs.bin wrong-fs.bin\n", argv[0]);
        return 2;
    }
    const auto gru = readFile(argv[1]);
    const auto stock = readFile(argv[2]);
    const auto gruFs = readFile(argv[3]);
    const auto stockFs = readFile(argv[4]);
    const auto wrongFs = readFile(argv[5]);

    // --- accepted images, any chunking ---
    for (size_t chunk : {2048u, 1u, 7u, 63u, 64u, 128u, 4096u, 100000u}) {
        FirmwareScanner s;
        CHECK_V(scan(gru, chunk, &s), Verdict::Ok);
        CHECK(s.hasGruClockMarker());
        CHECK_V(scan(stock, chunk, &s), Verdict::Ok);
        CHECK(s.isStockUltra());
        CHECK(!s.hasGruClockMarker());
    }
    CHECK_V(checkFirmwareHeader(gru.data(), 2048), Verdict::Ok);
    CHECK_V(checkFirmwareHeader(stock.data(), 2048), Verdict::Ok);
    CHECK_V(checkFilesystemHeader(gruFs.data(), 2048), Verdict::Ok);
    CHECK_V(checkFilesystemHeader(stockFs.data(), 2048), Verdict::Ok);

    // --- wrong kind in the wrong slot ---
    CHECK_V(checkFilesystemHeader(gru.data(), 2048), Verdict::BadFsMagic);
    CHECK_V(checkFilesystemHeader(stock.data(), 2048), Verdict::BadFsMagic);
    CHECK_V(checkFirmwareHeader(gruFs.data(), 2048), Verdict::BadMagic);
    CHECK_V(scan(gruFs, 2048), Verdict::BadMagic);

    // --- filesystem with another geometry (e.g. upstream 4m2m build, 2 MB) ---
    CHECK_V(checkFilesystemHeader(wrongFs.data(), 2048), Verdict::WrongFsGeometry);
    CHECK_V(checkFilesystemHeader(gruFs.data(), 63), Verdict::TooShort);
    CHECK_V(checkFilesystemHeader(nullptr, 0), Verdict::TooShort);
    std::vector<uint8_t> zeros(4096, 0), ffs(4096, 0xFF);
    CHECK_V(checkFilesystemHeader(zeros.data(), zeros.size()), Verdict::BadFsMagic);
    CHECK_V(checkFilesystemHeader(ffs.data(), ffs.size()), Verdict::BadFsMagic);

    // --- firmware without any known marker (e.g. upstream Open Firmware / ESPHome / other model) ---
    auto unknown = gru;
    blank(unknown, GRUCLOCK_IMAGE_MARKER);
    blank(unknown, "SmallTV-Ultra");
    blank(unknown, "Ultra-V9");
    CHECK_V(scan(unknown, 2048), Verdict::UnknownFirmware);
    auto stockNoVersion = stock;
    blank(stockNoVersion, "Ultra-V9");  // other GeekMagic model: model string alone is not enough
    CHECK_V(scan(stockNoVersion, 2048), Verdict::UnknownFirmware);

    // --- header problems ---
    auto badMagic = gru;
    badMagic[0] = 0xEA;
    CHECK_V(checkFirmwareHeader(badMagic.data(), 2048), Verdict::BadMagic);
    CHECK_V(scan(badMagic, 2048), Verdict::BadMagic);
    auto oneMb = gru;
    oneMb[3] = 0x20;  // 1 MB flash header
    CHECK_V(checkFirmwareHeader(oneMb.data(), 2048), Verdict::WrongFlashSize);
    auto noApp = gru;
    noApp[0x1000] = 0x00;
    CHECK_V(scan(noApp, 2048), Verdict::BadAppHeader);
    CHECK_V(checkFirmwareHeader(gru.data(), 3), Verdict::TooShort);

    // --- truncated uploads ---
    std::vector<uint8_t> head(gru.begin(), gru.begin() + 0x800);
    CHECK_V(scan(head, 2048), Verdict::TooShort);
    std::vector<uint8_t> half(gru.begin(), gru.begin() + gru.size() / 2);
    // marker may or may not be in the first half; must never be accepted unless the marker was seen
    {
        FirmwareScanner s;
        Verdict v = scan(half, 2048, &s);
        CHECK(v == Verdict::Ok ? (s.hasGruClockMarker() || s.isStockUltra()) : true);
    }

    // --- truncated / extended files (review finding: truncated images must never be activated) ---
    for (const auto* img : {&gru, &stock}) {
        bool ok = true;
        for (size_t cut : {1u, 2u, 15u, 16u, 17u, 100u, 2048u, 17000u, 100000u}) {
            std::vector<uint8_t> t(img->begin(), img->end() - cut);
            Verdict v = scan(t, 2048);
            if (v == Verdict::Ok) {
                ok = false;
                std::printf("  truncated by %zu accepted!\n", cut);
            }
        }
        CHECK(ok);
        auto extra = *img;
        extra.push_back(0xFF);
        CHECK_V(scan(extra, 2048), Verdict::TrailingData);
        auto extra16 = *img;
        extra16.insert(extra16.end(), 16, 0x00);
        CHECK_V(scan(extra16, 2048), Verdict::TrailingData);
    }
    CHECK_V(scan(std::vector<uint8_t>(gru.begin(), gru.end() - 1), 1), Verdict::Truncated);
    auto badSegs = gru;
    badSegs[0x1001] = 0;  // zero segments
    CHECK_V(scan(badSegs, 2048), Verdict::BadSegments);
    auto hugeSeg = gru;
    hugeSeg[0x1008 + 7] = 0x7F;  // first segment length ~2 GB
    CHECK_V(scan(hugeSeg, 2048), Verdict::BadSegments);

    // --- too large ---
    auto huge = gru;
    huge.resize(MAX_FIRMWARE_SIZE + 1, 0xFF);
    CHECK_V(scan(huge, 2048), Verdict::TooLarge);

    // --- marker split across chunk boundaries at every offset ---
    {
        std::vector<uint8_t> img(gru.begin(), gru.begin() + 0x1100);
        blank(img, GRUCLOCK_IMAGE_MARKER);
        blank(img, "SmallTV-Ultra");
        blank(img, "Ultra-V9");
        const size_t at = 0x1080;
        std::memcpy(img.data() + at, GRUCLOCK_IMAGE_MARKER, std::strlen(GRUCLOCK_IMAGE_MARKER));
        bool ok = true;
        for (size_t split = 1; split < 200 && ok; ++split) {
            FirmwareScanner s;
            s.add(img.data(), at - 100 + split);
            s.add(img.data() + at - 100 + split, img.size() - (at - 100 + split));
            ok = s.hasGruClockMarker() && s.verdict() == Verdict::Truncated;  // prefix only: marker found, file incomplete
        }
        CHECK(ok);
    }

    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
