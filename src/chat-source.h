/* TotalChatron by DarthPoti - fuente "chat en escena"
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <obs.h>
#include "chat.h"

typedef struct tc_chat_source tc_chat_source;

void tc_chat_source_register(void);
/* Reparte un mensaje a todas las fuentes de chat (desde cualquier hilo) */
void tc_chat_sources_broadcast(const tc_msg_t *m);
void tc_chat_source_push(tc_chat_source *s, const tc_msg_t *m);
tc_chat_source *tc_chat_source_from_obs(obs_source_t *src);
struct tc_config;
/* Aplica tamano, maximo de mensajes, estilo y fondo a todas las fuentes */
void tc_chat_sources_set_style(const struct tc_config *c);
/* Descarga (una vez) un emote y devuelve su ruta local (bfree) o NULL */
char *tc_emote_fetch(const char *url);
void tc_chat_source_stats(tc_chat_source *s, long *rendered, double *raster_ms);
