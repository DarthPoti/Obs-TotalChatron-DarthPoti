/* TotalChatron by DarthPoti - carga del plugin (fase 0)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Fase 0: registra la fuente de chat y, para pruebas, conecta los canales
 * de la variable TOTALCHATRON_CANALES ("twitch:canal,kick:canal,youtube:@x,tiktok:@y").
 * El panel y la configuracion llegan en la fase 1. */
#include <obs-module.h>
#include <util/bmem.h>
#include <util/platform.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <util/dstr.h>
#include <util/threading.h>
#include "chat.h"
#include "chat-source.h"
#include "qtbridge.h"
#include "version.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("totalchatron", "es-ES")

#define MAX_CONNS 16
static tc_conn_t *conns[MAX_CONNS];
static int n_conns;

/* Mensajes de prueba (TOTALCHATRON_DEMO=mensajes por segundo) */
static volatile long demo_quit;
static pthread_t demo_th;
static bool demo_on;

static void *demo_thread(void *arg)
{
	double rate = *(double *)arg;
	bfree(arg);
	const char *emote = getenv("TOTALCHATRON_DEMO_EMOTE");
	static const char *users[] = {"PixelPanda", "Clara Vega", "lucia.plays", "Toni_RS", "Grillo77", "LunaPixel", "mario.rush"};
	static const char *texts[] = {"buenas tardes a todos", "jajajaja el salto ese EMO", "el enlace del Discord esta en la descripcion",
				      "esa estrategia es de manual, bien jugado EMO EMO", "saludos desde Valencia",
				      "cuantas victorias llevamos hoy?", "EMO", "primera vez por aqui y me quedo, que buen directo"};
	long n = 0;
	while (!os_atomic_load_long(&demo_quit)) {
		tc_msg_t m = {0};
		m.platform = (tc_platform_t)(n % 4);
		m.kind = n % 11 == 5 ? TC_EV_NOTICE : n % 13 == 7 ? TC_EV_PAID : TC_EV_CHAT;
		char id[32];
		snprintf(id, sizeof(id), "demo%ld", n);
		m.id = bstrdup(id);
		m.user = bstrdup(users[n % 7]);
		m.user_id = bstrdup(users[n % 7]);
		m.flags = n % 5 == 1 ? 0x2 : n % 5 == 3 ? 0x8 : 0;
		const char *t = texts[n % 8];
		struct dstr txt = {0};
		dstr_init(&txt);
		for (const char *p = t; *p;) {
			if (!strncmp(p, "EMO", 3)) {
				size_t s = txt.len;
				dstr_cat(&txt, "rombo");
				if (emote)
					tc_msg_add_emote(&m, s, 5, emote);
				p += 3;
			} else {
				dstr_ncat(&txt, p, 1);
				p++;
			}
		}
		m.text = txt.array;
		if (m.kind == TC_EV_PAID)
			m.amount_text = bstrdup("5,00 EUR");
		m.channel = "demo";
		tc_chat_sources_broadcast(&m);
		tc_msg_free(&m);
		n++;
		os_sleep_ms((uint32_t)(1000.0 / rate));
	}
	return NULL;
}

static void on_msg(void *data, const tc_msg_t *m)
{
	(void)data;
	tc_chat_sources_broadcast(m);
}

const char *obs_module_name(void)
{
	return "TotalChatron";
}

const char *obs_module_description(void)
{
	return "Multichat nativo (Twitch, Kick, YouTube y TikTok) de la gama Tron. by DarthPoti";
}

bool obs_module_load(void)
{
	tc_qt_init();
	tc_chat_source_register();
	const char *env = getenv("TOTALCHATRON_CANALES");
	if (env && *env) {
		char *copy = bstrdup(env), *save = NULL;
		for (char *it = strtok_r(copy, ",", &save); it && n_conns < MAX_CONNS; it = strtok_r(NULL, ",", &save)) {
			char *colon = strchr(it, ':');
			if (!colon)
				continue;
			*colon = 0;
			tc_platform_t p = !strcmp(it, "twitch") ? TC_TWITCH : !strcmp(it, "kick") ? TC_KICK
				: !strcmp(it, "youtube") ? TC_YOUTUBE : TC_TIKTOK;
			conns[n_conns++] = tc_conn_start(p, colon + 1, on_msg, NULL);
		}
		bfree(copy);
	}
	const char *demo = getenv("TOTALCHATRON_DEMO");
	if (demo && atof(demo) > 0) {
		double *rate = bmalloc(sizeof(double));
		*rate = atof(demo);
		demo_on = pthread_create(&demo_th, NULL, demo_thread, rate) == 0;
	}
	blog(LOG_INFO, "[TotalChatron] version %s cargada (%d canales de prueba)", TC_VERSION, n_conns);
	return true;
}

void obs_module_unload(void)
{
	if (demo_on) {
		os_atomic_set_long(&demo_quit, 1);
		pthread_join(demo_th, NULL);
		demo_on = false;
	}
	for (int i = 0; i < n_conns; i++)
		tc_conn_stop(conns[i]);
	n_conns = 0;
}
