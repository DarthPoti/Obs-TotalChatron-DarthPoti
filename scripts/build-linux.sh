#!/usr/bin/env bash
# TotalChatron by DarthPoti - compila el plugin para Linux x86_64
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
# Requiere: gcc, g++, libobs-dev, libcurl4-openssl-dev, zlib1g-dev, qt6-base-dev
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION=${VERSION:-0.0.0-dev}
OUT="$ROOT/build/linux/totalchatron"
OBJ="$ROOT/build/linux/obj"
rm -rf "$OUT" "$OBJ"; mkdir -p "$OUT/bin/64bit" "$OUT/data" "$OBJ"
INC="-I${OBS_INC:-/usr/include/obs}"
for f in "$ROOT"/src/*.c; do
  gcc -c -fPIC -O2 -std=gnu11 -Wall -Wno-unused-parameter -DTC_UPDATER_POSIX -DTOTALCHATRON_VERSION="\"$VERSION\"" $INC "$f" -o "$OBJ/$(basename "$f").o"
done
QT="$(pkg-config --cflags Qt6Widgets)"
for f in "$ROOT"/src/*.cpp; do
  g++ -c -fPIC -O2 -std=c++17 -Wall $INC $QT "$f" -o "$OBJ/$(basename "$f").o"
done
g++ -shared "$OBJ"/*.o -o "$OUT/bin/64bit/totalchatron.so" \
  -lobs -lobs-frontend-api -lcurl -lz -lpthread -lm $(pkg-config --libs Qt6Widgets)
cp -r "$ROOT/data/." "$OUT/data/"
PKG="TotalChatron-$VERSION-linux-x86_64"
(cd "$ROOT/build/linux" && rm -rf "$PKG" && mkdir "$PKG" && cp -r totalchatron "$PKG/" \
  && cp "$ROOT/LICENSE" "$ROOT/README.md" "$PKG/" && tar -czf "$PKG.tar.gz" "$PKG")
echo "Listo: $OUT (copiar a ~/.config/obs-studio/plugins/) y build/linux/$PKG.tar.gz"
