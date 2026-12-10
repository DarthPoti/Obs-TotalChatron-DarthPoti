/* TotalChatron by DarthPoti - peticiones HTTPS sencillas (Twitch, Kick, YouTube, TikTok)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>

/* Hace una peticion HTTPS. headers: lineas "Nombre: valor" separadas por
 * "\r\n" (o NULL). body puede ser NULL. Devuelve la respuesta (terminada en
 * 0, liberar con bfree) o NULL si no hubo conexion; *status recibe el codigo
 * HTTP (0 sin conexion). */
char *tc_http(const char *method, const char *url, const char *headers,
		const char *body, long *status);

/* Igual, para respuestas binarias: *out_len recibe el tamano y, si want_header
 * no es NULL, *header_value su valor (bfree) o NULL. */
char *tc_http_ex(const char *method, const char *url, const char *headers, const char *body, long *status,
		 size_t *out_len, const char *want_header, char **header_value);

/* Codifica un texto para URL o formulario (liberar con bfree). */
char *tc_url_encode(const char *s);
