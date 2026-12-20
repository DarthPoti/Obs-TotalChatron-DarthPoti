/* TotalChatron by DarthPoti - piezas internas de los conectores
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "chat.h"
#include "ws.h"
#include <util/threading.h>

struct tc_conn {
	tc_platform_t platform;
	char *channel;
	char *key; /* clave de la API (Starvios) o NULL */
	tc_msg_cb cb;
	void *data;
	volatile long stop;
	volatile long refs;
	pthread_mutex_t mtx; /* protege cb y ws */
	tc_ws_t *ws;         /* conexion viva (para cortarla al parar) */
};

/* Entrega un mensaje (nada si ya se paro). */
void tc_conn_emit(tc_conn_t *c, tc_msg_t *m);
void tc_conn_status(tc_conn_t *c, tc_status_t st, const char *text);
/* Espectadores del directo ahora (-1 = no se sabe, p. ej. sin directo) */
void tc_conn_viewers(tc_conn_t *c, long long n);
/* Duerme ms (en trozos). false si hay que parar. */
bool tc_conn_sleep(tc_conn_t *c, int ms);
static inline bool tc_conn_stopping(tc_conn_t *c)
{
	return os_atomic_load_long(&c->stop) != 0;
}
void tc_conn_set_ws(tc_conn_t *c, tc_ws_t *ws);

/* Bucles de cada red: vuelven cuando hay que parar */
void tc_run_twitch(tc_conn_t *c);
void tc_run_kick(tc_conn_t *c);
void tc_run_youtube(tc_conn_t *c);
void tc_run_tiktok(tc_conn_t *c);
void tc_run_starvios(tc_conn_t *c);

/* Utilidades */
char *tc_strndup(const char *s, size_t n);
/* Busca "needle" en hay y devuelve el texto entre comillas que sigue a
 * prefix tras needle (p.ej. "\"videoId\":\""). bfree. */
char *tc_extract_between(const char *hay, const char *prefix, char end);
