/* TotalChatron by DarthPoti - multichat nativo de la gama Tron
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Twitch, Kick, YouTube, TikTok y Starvios en un panel (ventana aparte y acoplable)
 * y en una fuente nativa para la escena, sin navegador por dentro.
 *
 * Pruebas: TOTALCHATRON_CANALES="twitch:canal,kick:canal,youtube:@x,tiktok:@y,starvios:usuario:stv_clave"
 * sustituye los canales guardados (sin guardar), TOTALCHATRON_DEMO=mensajes
 * por segundo manda mensajes de prueba y TOTALCHATRON_ABRIR_PANEL abre el
 * panel al arrancar. */
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/bmem.h>
#include <util/platform.h>
#include <util/dstr.h>
#include <util/threading.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "chat.h"
#include "chat-source.h"
#include "extra-sources.h"
#include "config.h"
#include "hub.h"
#include "voice.h"
#include "guide.h"
#include "updater.h"
#include "qtbridge.h"
#include "ui-core.h"
#include "version.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("totalchatron", "es-ES")
OBS_MODULE_AUTHOR("DarthPoti")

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
	static const char *texts_es[] = {"buenas tardes a todos", "jajajaja el salto ese EMO", "el enlace del Discord esta en la descripcion",
				      "esa estrategia es de manual, bien jugado EMO EMO", "saludos desde Valencia",
				      "cuantas victorias llevamos hoy?", "EMO", "primera vez por aqui y me quedo, que buen directo"};
	static const char *texts_en[] = {"good evening everyone", "lmao that jump EMO", "the Discord link is in the description",
				      "textbook strategy, well played EMO EMO", "greetings from Valencia",
				      "how many wins so far today?", "EMO", "first time here and I'm staying, great stream"};
	/* textos de prueba en el idioma de OBS (capturas de la guia) */
	const char *loc = obs_get_locale();
	bool es = !loc || !strncmp(loc, "es", 2);
	const char **texts = es ? texts_es : texts_en;
	long n = 0;
	while (!os_atomic_load_long(&demo_quit)) {
		tc_msg_t m = {0};
		m.platform = (tc_platform_t)(n % TC_PLATFORM_COUNT);
		m.kind = n % 11 == 5 ? TC_EV_NOTICE : n % 13 == 7 ? TC_EV_PAID : TC_EV_CHAT;
		char id[32];
		snprintf(id, sizeof(id), "demo%ld", n);
		m.id = bstrdup(id);
		m.user = bstrdup(users[n % 7]);
		m.user_id = bstrdup(users[n % 7]);
		m.flags = n % 5 == 1 ? TC_F_MOD : n % 5 == 3 ? TC_F_SUB : 0;
		const char *t = texts[n % 8];
		struct dstr txt = {0};
		dstr_init(&txt);
		for (const char *p = t; *p;) {
			if (!strncmp(p, "EMO", 3)) {
				size_t s = txt.len;
				dstr_cat(&txt, es ? "rombo" : "Kappa");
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
			m.amount_text = bstrdup(es ? "5,00 EUR" : "$5.00");
		m.channel = "demo";
		tc_hub_push(&m);
		tc_msg_free(&m);
		n++;
		os_sleep_ms((uint32_t)(1000.0 / rate));
	}
	return NULL;
}

/* TOTALCHATRON_CANALES: canales de prueba en lugar de los guardados.
 * TOTALCHATRON_ESTILO="estilo:fondo[:tamano]": estilo de prueba.
 * TOTALCHATRON_VOZ="modo[:voz]": enciende la voz (0 todo, 1 eventos, 2 mods/subs). */
static void env_channels(void)
{
	const char *voz = getenv("TOTALCHATRON_VOZ");
	if (voz && *voz) {
		struct tc_config c;
		tc_config_get(&c);
		c.voice_on = true;
		c.voice_mode = atoi(voz) % 3;
		const char *name = strchr(voz, ':');
		snprintf(c.voice, sizeof(c.voice), "%s", name ? name + 1 : "");
		tc_config_set_temp(&c);
	}
	const char *sty = getenv("TOTALCHATRON_ESTILO");
	if (sty && *sty) {
		struct tc_config c;
		tc_config_get(&c);
		char buf[96];
		snprintf(buf, sizeof(buf), "%s", sty);
		char *bgp = strchr(buf, ':');
		if (bgp) {
			*bgp++ = 0;
			char *sz = strchr(bgp, ':');
			if (sz) {
				*sz++ = 0;
				c.font_px = atoi(sz);
			}
			snprintf(c.background, sizeof(c.background), "%.31s", bgp);
		}
		snprintf(c.style, sizeof(c.style), "%.31s", buf);
		tc_config_set_temp(&c);
	}
	const char *env = getenv("TOTALCHATRON_CANALES");
	if (!env || !*env)
		return;
	struct tc_config c;
	tc_config_get(&c);
	c.num_ch = 0;
	char *copy = bstrdup(env), *save = NULL;
	for (char *it = strtok_r(copy, ",", &save); it && c.num_ch < TC_MAX_CHANNELS; it = strtok_r(NULL, ",", &save)) {
		char *colon = strchr(it, ':');
		if (!colon)
			continue;
		*colon = 0;
		struct tc_channel_cfg *ch = &c.ch[c.num_ch++];
		ch->platform = !strcmp(it, "twitch") ? TC_TWITCH
			       : !strcmp(it, "kick")  ? TC_KICK
			       : !strcmp(it, "youtube") ? TC_YOUTUBE
			       : !strcmp(it, "starvios") ? TC_STARVIOS
							: TC_TIKTOK;
		/* starvios:usuario:stv_clave */
		char *k = ch->platform == TC_STARVIOS ? strchr(colon + 1, ':') : NULL;
		if (k) {
			*k = 0;
			snprintf(ch->key, sizeof(ch->key), "%s", k + 1);
		}
		snprintf(ch->channel, sizeof(ch->channel), "%s", colon + 1);
		ch->enabled = true;
	}
	bfree(copy);
	tc_config_set_temp(&c);
}

const char *obs_module_name(void)
{
	return "TotalChatron";
}

const char *obs_module_description(void)
{
	return "TotalChatron by DarthPoti: multichat nativo de Twitch, Kick, YouTube, TikTok y Starvios (gama Tron)";
}

static void open_panel(void *data)
{
	(void)data;
	if (!tc_qt_panel_show())
		blog(LOG_WARNING, "[TotalChatron] el panel no esta disponible (falta la parte Qt)");
}

static void test_open(enum obs_frontend_event ev, void *data)
{
	if (ev == OBS_FRONTEND_EVENT_FINISHED_LOADING)
		open_panel(data);
}

static obs_data_t *state_load(char **path)
{
	*path = obs_module_config_path("estado.json");
	if (!*path)
		return NULL;
	obs_data_t *st = obs_data_create_from_json_file_safe(*path, "bak");
	return st ? st : obs_data_create();
}

static void state_save(obs_data_t *st, const char *path)
{
	char *dir = obs_module_config_path("");
	if (dir) {
		os_mkdirs(dir);
		bfree(dir);
	}
	obs_data_save_json_safe(st, path, "tmp", "bak");
}

/* Al cerrar OBS: si la ventana estaba abierta, se vuelve a abrir la proxima vez */
void tc_panel_remember(bool open, const char *geom)
{
	char *p = NULL;
	obs_data_t *st = state_load(&p);
	if (st) {
		obs_data_set_bool(st, "ventana_abierta", open);
		if (geom && *geom)
			obs_data_set_string(st, "ventana_posicion", geom);
		state_save(st, p);
		obs_data_release(st);
	}
	bfree(p);
}

/* La ventana del panel se abre sola la primera vez (la guia sale encima) y
 * cada vez que OBS se cerro con ella abierta, donde estaba.
 * El panel acoplable lo guarda OBS: Paneles › TotalChatron. */
static void first_open(enum obs_frontend_event ev, void *data)
{
	if (ev != OBS_FRONTEND_EVENT_FINISHED_LOADING)
		return;
	char *p = NULL;
	obs_data_t *st = state_load(&p);
	if (!st) {
		bfree(p);
		return;
	}
	if (!obs_data_get_bool(st, "panel_abierto")) {
		obs_data_set_bool(st, "panel_abierto", true);
		state_save(st, p);
		open_panel(data);
	} else if (obs_data_get_bool(st, "ventana_abierta")) {
		const struct tc_qt_fns *q = tc_qt();
		if (q->panel_restore)
			q->panel_restore(TC_UI_ABI, tc_core_api_get(), obs_data_get_string(st, "ventana_posicion"));
		else
			open_panel(data);
	}
	obs_data_release(st);
	bfree(p);
}

bool obs_module_load(void)
{
	tc_pin_module();
	tc_qt_init();
	tc_chat_source_register();
	tc_extra_sources_register();
	tc_config_load();
	env_channels();
	tc_hub_init();
	tc_voice_init();
	const char *demo = getenv("TOTALCHATRON_DEMO");
	if (demo && atof(demo) > 0) {
		double *rate = bmalloc(sizeof(double));
		*rate = atof(demo);
		demo_on = pthread_create(&demo_th, NULL, demo_thread, rate) == 0;
	}
	blog(LOG_INFO, "[TotalChatron] by DarthPoti, version %s cargado", TC_VERSION);
	return true;
}

void obs_module_post_load(void)
{
	/* sin interfaz de OBS (pruebas) no hay menu ni panel */
	if (!obs_frontend_get_main_window())
		return;
	tc_menu_add(obs_module_text("Menu.Panel"), obs_module_text("Menu.PanelPlano"), -1, open_panel, NULL);
	tc_qt_dock_add();
	tc_guide_init();
	tc_updater_init();
	if (getenv("TOTALCHATRON_ABRIR_PANEL"))
		obs_frontend_add_event_callback(test_open, NULL);
	else
		obs_frontend_add_event_callback(first_open, NULL);
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(first_open, NULL);
	obs_frontend_remove_event_callback(test_open, NULL);
	tc_guide_shutdown();
	tc_menu_shutdown();
	tc_updater_shutdown();
	if (demo_on) {
		os_atomic_set_long(&demo_quit, 1);
		pthread_join(demo_th, NULL);
		demo_on = false;
	}
	tc_voice_shutdown();
	tc_hub_shutdown();
}
