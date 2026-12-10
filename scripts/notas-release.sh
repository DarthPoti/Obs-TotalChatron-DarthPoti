#!/usr/bin/env bash
# TotalChatron by DarthPoti - descripcion de la release de GitHub
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Imagen de cabecera + novedades de esa version (sacadas de CHANGELOG.md) +
# instalacion. Uso: scripts/notas-release.sh 1.0.1 > notas.md
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
V="${1:?Indica la version, p. ej. 1.0.1}"
REPO="DarthPoti/Obs-TotalChatron-DarthPoti"

# seccion "## <version> ..." hasta la siguiente "## "
NOTAS="$(awk -v v="$V" '
  /^## / { if (dentro) exit; if (index($0, "## " v " ") == 1 || $0 == "## " v) { dentro = 1; next } }
  dentro { print }' "$ROOT/CHANGELOG.md")"
if [ -z "${NOTAS//[[:space:]]/}" ]; then
  # sin seccion con ese numero: la primera del historial (la mas reciente)
  echo "AVISO: no hay seccion '## $V' en CHANGELOG.md; uso la primera" >&2
  NOTAS="$(awk '/^## / { n++; if (n > 1) exit; next } n == 1 { print }' "$ROOT/CHANGELOG.md")"
fi

cat <<MD
<p align="center"><img src="https://github.com/$REPO/raw/v$V/assets/totalchatron-social-1280x640.png" alt="TotalChatron by DarthPoti" width="720"></p>

# TotalChatron $V by DarthPoti

## Novedades
$NOTAS

## Instalación
- **Windows**: descarga \`TotalChatron-$V-windows-x64-instalador.exe\` y ejecútalo con OBS cerrado (o acepta el aviso de actualización al abrir OBS). Se instala en \`C:\\ProgramData\\obs-studio\\plugins\\totalchatron\\\`. El zip de Windows es para instalarlo a mano (ver README).
- **macOS**: descarga el zip de Mac, descomprímelo y abre \`instalar.command\`.
- **Linux**: descarga el \`.tar.gz\` y copia la carpeta \`totalchatron\` a \`~/.config/obs-studio/plugins/\`.

Historial completo: [CHANGELOG.md](https://github.com/$REPO/blob/v$V/CHANGELOG.md)

Desarrollado con ayuda de IA (ver «Uso de IA» en el README).
MD
