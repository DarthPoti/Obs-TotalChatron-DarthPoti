#!/usr/bin/env bash
# TotalChatron by DarthPoti - comprueba que la DLL de Windows solo usa
# funciones que OBS exporta de verdad (si falta una, Windows no carga el
# plugin: error 127). Compara obs.def / obs-frontend-api.def con las DLL de
# una version real de OBS para Windows.
# Uso: scripts/comprobar-exports.sh <carpeta con obs.def> <carpeta bin/64bit de OBS>
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
DEFS="${1:?carpeta con obs.def}"
BIN="${2:?carpeta bin/64bit de OBS}"
OBJDUMP="${OBJDUMP:-x86_64-w64-mingw32-objdump}"
fallo=0
for par in "obs.def:obs.dll" "obs-frontend-api.def:obs-frontend-api.dll"; do
  def="$DEFS/${par%%:*}"; dll="$BIN/${par##*:}"
  exp="$("$OBJDUMP" -p "$dll" | grep -oP '^\s*\[\s*\d+\]\s+\K\S+' | sort -u)"
  faltan="$(tail -n +3 "$def" | sort -u | comm -23 - <(echo "$exp"))"
  if [ -n "$faltan" ]; then
    echo "ERROR: ${par##*:} de OBS no exporta:"; echo "$faltan" | sed 's/^/  /'; fallo=1
  else
    echo "OK: ${par##*:} exporta las $(tail -n +3 "$def" | wc -l) funciones que usa TotalChatron"
  fi
done
exit $fallo
