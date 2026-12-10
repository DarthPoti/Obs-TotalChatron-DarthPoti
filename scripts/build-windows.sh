#!/usr/bin/env bash
# TotalChatron by DarthPoti - compila el plugin para Windows x64 con MinGW-w64
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Uso: OBS_LIBOBS=/ruta/obs-studio/libobs ZLIB_SRC=/ruta/zlib-1.3.1 \
#      [UI_DLL=totalchatron-ui.dll] scripts/build-windows.sh
# El dibujo de las tarjetas (Qt) va en totalchatron-ui.dll, compilada con
# MSVC (scripts/build-ui-windows.cmd) porque el Qt de OBS para Windows es MSVC.
# zlib (descomprimir el chat de TikTok) va dentro del plugin.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
: "${OBS_LIBOBS:?Indica OBS_LIBOBS (carpeta libobs del codigo de OBS)}"
: "${ZLIB_SRC:?Indica ZLIB_SRC (codigo de zlib)}"
: "${OBS_FRONTEND:=$OBS_LIBOBS/../UI/obs-frontend-api}"
CC=${CC:-x86_64-w64-mingw32-gcc}
DLLTOOL=${DLLTOOL:-x86_64-w64-mingw32-dlltool}
VERSION=${VERSION:-0.0.0-dev}
OUT="$ROOT/build/windows"
OBJ="$OUT/obj"
rm -rf "$OUT"; mkdir -p "$OBJ" "$OUT/shim"

cat > "$OUT/shim/obsconfig.h" <<'H'
#pragma once
#define OBS_RELEASE_CANDIDATE 0
#define OBS_BETA 0
H

for f in adler32 crc32 inffast inflate inftrees zutil; do
  $CC -O2 -c "$ZLIB_SRC/$f.c" -o "$OBJ/z_$f.o"
done

CFLAGS="-O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-missing-braces -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DTOTALCHATRON_VERSION=\"$VERSION\" \
 -include $ROOT/scripts/mingw-msvc-intrin.h -I$OUT/shim -I$OBS_LIBOBS -I$OBS_FRONTEND -I$ZLIB_SRC"
for f in "$ROOT"/src/*.c; do
  $CC $CFLAGS -c "$f" -o "$OBJ/$(basename "${f%.c}").o"
done

LDFLAGS="-shared -static-libgcc -Wl,--enable-stdcall-fixup"
LIBS="-Wl,-Bstatic -lwinpthread -Wl,-Bdynamic -lwinhttp -lwinmm -lbcrypt -lshell32 -lole32 -luser32 -lws2_32 -lm"

# 1) enlazar sin libobs para saber que funciones vienen de obs.dll
set +e
$CC $LDFLAGS -o "$OUT/tmp.dll" "$OBJ"/*.o $LIBS 2> "$OUT/undef.log"
set -e
grep -o "undefined reference to \`[^']*'" "$OUT/undef.log" | sed "s/undefined reference to \`//; s/'$//" | sort -u > "$OUT/undef.txt"
{ echo "LIBRARY obs.dll"; echo "EXPORTS"; grep -v '^obs_frontend_' "$OUT/undef.txt"; } > "$OUT/obs.def"
{ echo "LIBRARY obs-frontend-api.dll"; echo "EXPORTS"; grep '^obs_frontend_' "$OUT/undef.txt" || true; } > "$OUT/obs-frontend-api.def"
# Seguridad: una funcion del sistema (o de zlib) tomada como de OBS impide
# cargar el plugin, y os_fopen con MinGW cierra OBS (FILE de otro CRT).
if grep -E '^(__imp_|__iso_|_Interlocked|__WSA|WSA|WinHttp|inflate|deflate|crc32|adler32|os_fopen$)' "$OUT/obs.def"; then
  echo "ERROR: funciones del sistema, de zlib (o os_fopen) tomadas como de obs.dll" >&2
  exit 1
fi
echo "Funciones de libobs usadas: $(($(wc -l < "$OUT/obs.def") - 2)); de la interfaz: $(($(wc -l < "$OUT/obs-frontend-api.def") - 2))"
$DLLTOOL -d "$OUT/obs.def" -l "$OUT/libobs.dll.a" -D obs.dll
$DLLTOOL -d "$OUT/obs-frontend-api.def" -l "$OUT/libobs-frontend-api.dll.a" -D obs-frontend-api.dll

# 2) enlace final
$CC $LDFLAGS -o "$OUT/totalchatron.dll" "$OBJ"/*.o "$OUT/libobs.dll.a" "$OUT/libobs-frontend-api.dll.a" $LIBS
rm -f "$OUT/tmp.dll"

# 3) paquete con la estructura de la carpeta de OBS
PKG="$OUT/TotalChatron-$VERSION-windows-x64"
mkdir -p "$PKG/obs-plugins/64bit" "$PKG/data/obs-plugins/totalchatron"
cp "$OUT/totalchatron.dll" "$PKG/obs-plugins/64bit/"
cp -r "$ROOT/data/." "$PKG/data/obs-plugins/totalchatron/"
if [ -n "${UI_DLL:-}" ] && [ -f "$UI_DLL" ]; then
  cp "$UI_DLL" "$PKG/data/obs-plugins/totalchatron/totalchatron-ui.dll"
else
  echo "AVISO: sin totalchatron-ui.dll; la fuente no podra dibujar"
fi
cp "$ROOT/LICENSE" "$ROOT/README.md" "$PKG/" 2>/dev/null || true
(cd "$OUT" && rm -f "$(basename "$PKG").zip" && zip -qr "$(basename "$PKG").zip" "$(basename "$PKG")")
echo "Listo: $PKG.zip"

# 4) instalador (si hay NSIS y diseno)
if command -v makensis >/dev/null && [ -f "$ROOT/installer/totalchatron.nsi" ]; then
  VIVER="$(echo "$VERSION" | sed "s/[^0-9.].*//")"
  makensis -V2 -DVERSION="$VERSION" -DVIVERSION="${VIVER:-0.0.0}" -DPKG="$PKG" \
    -DOUTFILE="$OUT/TotalChatron-$VERSION-windows-x64-instalador.exe" \
    "$ROOT/installer/totalchatron.nsi"
  (cd "$OUT" && sha256sum "TotalChatron-$VERSION-windows-x64-instalador.exe" "$(basename "$PKG").zip" > SHA256SUMS.txt)
  echo "Instalador: $OUT/TotalChatron-$VERSION-windows-x64-instalador.exe"
fi
