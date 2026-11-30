#!/bin/bash
# Builds an installer package (dist/CanonG3910Mac-<ver>.pkg) on macOS.
# Useful for installing on several Macs.  Unsigned: install it with
#   sudo installer -pkg dist/CanonG3910Mac-1.0.0.pkg -target /
set -euo pipefail

VERSION="${VERSION:-1.0.0}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ROOT="$HERE/build/pkgroot"
FILTER_DIR="/Library/Printers/Canon/G3910"
PPD_DIR="/Library/Printers/PPDs/Contents/Resources"

rm -rf "$ROOT"; mkdir -p "$ROOT$FILTER_DIR" "$ROOT$PPD_DIR" "$HERE/dist"
CFLAGS=(-O2 -Wall -Wextra -Wno-deprecated-declarations -std=gnu11
        -arch arm64 -arch x86_64 -mmacosx-version-min=11.0)
clang "${CFLAGS[@]}" -o "$ROOT$FILTER_DIR/rastertocanonijg3910" \
      "$HERE/src/rastertocanonijg3910.c" "$HERE/src/ivec.c" "$HERE/src/pwgwrite.c" -lcups
clang "${CFLAGS[@]}" -o "$ROOT$FILTER_DIR/cmdtocanonijg3910" \
      "$HERE/src/cmdtocanonijg3910.c" "$HERE/src/ivec.c" -lcups
chmod 755 "$ROOT$FILTER_DIR"/*
install -m 644 "$HERE/ppd/canon-g3910-mac.ppd" "$ROOT$PPD_DIR/"
xattr -cr "$ROOT" 2>/dev/null || true

pkgbuild --root "$ROOT" --identifier org.local.canon-g3910-mac \
         --version "$VERSION" --ownership recommended --install-location / \
         "$HERE/dist/CanonG3910Mac-$VERSION.pkg"
ls -lh "$HERE/dist/CanonG3910Mac-$VERSION.pkg"
