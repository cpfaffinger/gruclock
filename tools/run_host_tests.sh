#!/usr/bin/env bash
# GruClock host unit tests (pure C++ modules, no hardware needed).
#
#   Linux / macOS / CI:   tools/run_host_tests.sh          (needs a C++17 compiler: c++ / g++ / clang++)
#   Windows (Git Bash):   tools/run_host_tests.sh          (needs: pip install ziglang, and WSL with any distro)
#
# The image-check test runs against the real images: the GruClock build (.pio/build/esp12e, run
# `pio run` and `pio run -t buildfs` first) and the official GeekMagic SmallTV-Ultra V9.0.50 firmware,
# which is downloaded from the manufacturer's GitHub repository if STOCK_FW is not set.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$REPO/.pio/hosttest"
PIO="$REPO/.pio/build/esp12e"
mkdir -p "$OUT"

case "$(uname -s)" in
  MINGW* | MSYS* | CYGWIN*) WINDOWS=1 ;;
  *) WINDOWS=0 ;;
esac

if [ "$WINDOWS" = 1 ]; then
  # cross-compile for linux-musl (POSIX TZ support like newlib) and run inside WSL
  CXX=(python -m ziglang c++ -target x86_64-linux-musl -static)
  hostpath() { echo "/mnt$(cygpath -u "$1")"; }
  run() { MSYS_NO_PATHCONV=1 wsl -- "$@"; }
  MKLFS="$HOME/.platformio/packages/tool-mklittlefs/mklittlefs.exe"
  fspath() { cygpath -m "$1"; }
else
  CXX=(${CXX:-c++})
  hostpath() { echo "$1"; }
  run() { "$@"; }
  MKLFS="$HOME/.platformio/packages/tool-mklittlefs/mklittlefs"
  fspath() { echo "$1"; }
fi
FLAGS=(-std=c++17 -O1 -Wall -Wextra -Werror -I "$REPO/include")

echo "== TimeMath"
"${CXX[@]}" "${FLAGS[@]}" "$REPO/src/clock/TimeMath.cpp" "$REPO/test/host/test_timemath.cpp" -o "$OUT/test_timemath"
run "$(hostpath "$OUT/test_timemath")"

echo "== ColorMath"
"${CXX[@]}" "${FLAGS[@]}" "$REPO/src/clock/ColorMath.cpp" "$REPO/test/host/test_colormath.cpp" -o "$OUT/test_colormath"
run "$(hostpath "$OUT/test_colormath")"

echo "== PerimeterBar"
"${CXX[@]}" "${FLAGS[@]}" "$REPO/src/clock/PerimeterBar.cpp" "$REPO/test/host/test_perimeterbar.cpp" -o "$OUT/test_perimeterbar"
run "$(hostpath "$OUT/test_perimeterbar")"

echo "== ImageCheck (real images)"
if [ ! -f "$PIO/firmware.bin" ] || [ ! -f "$PIO/littlefs.bin" ]; then
  echo "skipped: build first (pio run && pio run -t buildfs)"
  exit 0
fi
STOCK_FW="${STOCK_FW:-$OUT/FW-Smalltv-Ultra-V9.0.50.bin}"
if [ ! -f "$STOCK_FW" ]; then
  echo "downloading the official SmallTV-Ultra V9.0.50 firmware for the test..."
  curl -sSfL -o "$OUT/stock.zip" \
    "https://raw.githubusercontent.com/GeekMagicClock/smalltv-ultra/main/Ultra-V9.0.50/FW-Smalltv-Ultra-V9.0.50.zip"
  unzip -o -q "$OUT/stock.zip" -d "$OUT"
  STOCK_FW="$OUT/FW-Smalltv-Ultra-V9.0.50.bin"
fi
# a LittleFS image with a different geometry (2 MB, like an upstream 4m2m build) must be rejected
mkdir -p "$OUT/wrongfs_src" && echo test > "$OUT/wrongfs_src/a.txt"
"$MKLFS" -c "$(fspath "$OUT/wrongfs_src")" -b 8192 -p 256 -s 2072576 "$(fspath "$OUT/wrong-fs.bin")" >/dev/null
"${CXX[@]}" "${FLAGS[@]}" "$REPO/src/boot/ImageCheck.cpp" "$REPO/test/host/test_imagecheck.cpp" -o "$OUT/test_imagecheck"
# 4th argument: a second valid filesystem image for this device (here the GruClock image again)
run "$(hostpath "$OUT/test_imagecheck")" "$(hostpath "$PIO/firmware.bin")" "$(hostpath "$STOCK_FW")" \
    "$(hostpath "$PIO/littlefs.bin")" "$(hostpath "$PIO/littlefs.bin")" "$(hostpath "$OUT/wrong-fs.bin")"
