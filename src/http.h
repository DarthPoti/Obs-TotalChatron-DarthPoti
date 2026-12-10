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

/* Codifica un texto para URL o formulario (liberar con bfree). */
char *tc_url_encode(const char *s);
