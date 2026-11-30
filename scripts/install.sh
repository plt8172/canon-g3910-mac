#!/bin/bash
# Builds the filters on this Mac and installs the driver.
#   ./scripts/install.sh            build + install (asks for your password)
# Needs the Xcode command line tools:  xcode-select --install
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
FILTER_DIR="/Library/Printers/Canon/G3910"
PPD_DIR="/Library/Printers/PPDs/Contents/Resources"
BUILD="$HERE/build"

[[ "$(uname -s)" == "Darwin" ]] || { echo "이 스크립트는 macOS 전용입니다." >&2; exit 1; }
command -v clang >/dev/null || { echo "Xcode 명령줄 도구가 필요합니다: xcode-select --install" >&2; exit 1; }

echo "==> 필터 컴파일 (Apple Silicon + Intel 유니버설)"
mkdir -p "$BUILD"
CFLAGS=(-O2 -Wall -Wextra -Wno-deprecated-declarations -std=gnu11
        -arch arm64 -arch x86_64 -mmacosx-version-min=11.0)
clang "${CFLAGS[@]}" -o "$BUILD/rastertocanonijg3910" \
      "$HERE/src/rastertocanonijg3910.c" "$HERE/src/ivec.c" "$HERE/src/pwgwrite.c" -lcups
clang "${CFLAGS[@]}" -o "$BUILD/cmdtocanonijg3910" \
      "$HERE/src/cmdtocanonijg3910.c" "$HERE/src/ivec.c" -lcups
lipo -info "$BUILD/rastertocanonijg3910"

echo "==> PPD 검사"
cupstestppd -W none "$HERE/ppd/canon-g3910-mac.ppd" | grep -v 'Missing cupsFilter' || true

echo "==> 설치 (관리자 암호가 필요합니다)"
sudo mkdir -p "$FILTER_DIR" "$PPD_DIR"
sudo install -m 755 -o root -g wheel "$BUILD/rastertocanonijg3910" "$BUILD/cmdtocanonijg3910" "$FILTER_DIR/"
sudo install -m 644 -o root -g wheel "$HERE/ppd/canon-g3910-mac.ppd" "$PPD_DIR/canon-g3910-mac.ppd"
# Locally built binaries carry no quarantine flag, but clear it in case the
# folder came from a browser download.
sudo xattr -dr com.apple.quarantine "$FILTER_DIR" 2>/dev/null || true

echo
echo "설치 완료. 이제 프린터를 추가하세요:"
echo "  Wi-Fi:  $HERE/scripts/add-printer.sh 192.168.0.23   (프린터 IP)"
echo "  USB:    $HERE/scripts/add-printer.sh usb"
