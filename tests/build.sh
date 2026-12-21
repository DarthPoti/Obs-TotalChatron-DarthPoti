#!/bin/sh
# Compila la prueba de conectores en Linux (necesita libobs-dev y libcurl4-openssl-dev)
set -e
cd "$(dirname "$0")/.."
mkdir -p build-tests
gcc -O1 -g -Wall -Wextra -Wno-unused-parameter -I/usr/include/obs -o build-tests/chat_cli tests/chat_cli.c \
  src/conn.c src/ws.c src/http.c src/twitch.c src/kick.c src/youtube.c src/tiktok.c src/starvios.c src/emotes3p.c \
  -lobs -lcurl -lpthread -lz
echo build-tests/chat_cli
