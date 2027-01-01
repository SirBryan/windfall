#!/bin/bash
# SPDX-License-Identifier: MIT
# Builds Windfall.app without a driver extension, not signed yet. Needs the Command Line Tools.
# Usage: hosts/mac/app/build.sh APP VERSION BUILD [-DWINDFALL_KERNEL]   (that: for a Raspberry Pi 5 or an Ampere Altra, see menu.mm)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
APP="$1" VERSION="$2" BUILD="$3"
OBJ="$(mktemp -d)"
trap 'rm -rf "${OBJ:?}"' EXIT
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
FLAGS=(-arch arm64 -mmacosx-version-min=26.0 -fobjc-arc -O2 -Wall -Wextra -Wno-unused-parameter -I"$HERE/../../../include" -I"$HERE/.." "${@:4}")
xcrun --sdk macosx clang++ "${FLAGS[@]}" -std=gnu++20 -c "$HERE/menu.mm" -o "$OBJ/menu.o"
xcrun --sdk macosx clang "${FLAGS[@]}" "$HERE/main.m" "$HERE/helper.c" "$OBJ/menu.o" -lc++ -framework AppKit -framework Foundation -framework IOKit \
    -framework ServiceManagement -framework SystemExtensions -framework UniformTypeIdentifiers -o "$APP/Contents/MacOS/Windfall"
sed "s/@BUILD@/$BUILD/; s/@VERSION@/$VERSION/" "$HERE/Info.plist" >"$APP/Contents/Info.plist"
cp "$HERE/Windfall.icns" "$APP/Contents/Resources/"
plutil -lint "$APP/Contents/Info.plist"
