/* TotalChatron by DarthPoti - cliente WebSocket minimo (wss:// y ws://)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Windows: WinHTTP (WebSocket del sistema). Mac y Linux: libcurl en modo
 * CONNECT_ONLY + protocolo WebSocket propio, porque el libcurl del sistema
 * (Ubuntu 24.04: 8.5.0, macOS) no trae WebSocket activado. */
#pragma once
#include <stddef.h>
#include <stdbool.h>

typedef struct tc_ws tc_ws_t;

/* Conecta (bloquea como mucho ~15 s). NULL si falla; err recibe el motivo. */
tc_ws_t *tc_ws_connect(const char *url, char *err, size_t errlen);
/* Igual, con cabeceras extra ("Nombre: valor\r\n" cada una; puede incluir User-Agent) */
tc_ws_t *tc_ws_connect_ex(const char *url, const char *headers, char *err, size_t errlen);

/* Espera un mensaje de texto hasta timeout_ms.
 * 1 = mensaje en *msg (terminado en 0, liberar con bfree)
 * 0 = no llego nada en ese tiempo
 * -1 = conexion cerrada o error (cerrar con tc_ws_close) */
int tc_ws_recv(tc_ws_t *ws, char **msg, size_t *len, int timeout_ms);

/* Envia un mensaje binario (TikTok) */
bool tc_ws_send_binary(tc_ws_t *ws, const void *data, size_t len);

bool tc_ws_send_text(tc_ws_t *ws, const char *text);

/* Corta una espera en tc_ws_recv desde otro hilo (la hace devolver -1). */
void tc_ws_abort(tc_ws_t *ws);

void tc_ws_close(tc_ws_t *ws);
