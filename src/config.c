/* TotalChatron by DarthPoti - ajustes (se guardan en ajustes.json)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <obs-module.h>
#include <util/platform.h>
#include <util/threading.h>
#include <util/dstr.h>
#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include "config.h"
#include "chat.h"

static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static struct tc_config cfg;
static bool loaded;

static const char *plat_id[TC_PLATFORM_COUNT] = {"twitch", "kick", "youtube", "tiktok", "starvios"};

static int plat_from(const char *s)
{
	for (int i = 0; i < TC_PLATFORM_COUNT; i++)
		if (s && !strcmp(s, plat_id[i]))
			return i;
	return -1;
}

static void copy(char *dst, size_t n, const char *src)
{
	snprintf(dst, n, "%s", src ? src : "");
}

static int clampi(long long v, int lo, int hi)
{
	return v < lo ? lo : v > hi ? hi : (int)v;
}

void tc_config_defaults(struct tc_config *c)
{
	memset(c, 0, sizeof(*c));
	copy(c->style, sizeof(c->style), "tactico");
	copy(c->background, sizeof(c->background), "placa");
	c->font_px = 17;
	c->max_msgs = 9;
	c->show_events = true;
	for (int i = 0; i < TC_PLATFORM_COUNT; i++)
		c->show_platform[i] = true;
	c->voice_on = false;
	c->voice_mode = TC_VOICE_ALL;
	c->voice_rate = 0;
	c->voice_volume = 80;
	c->voice_names = true;
	c->panel_px = 14;
	c->live_px = 24;
	c->prompt_mask = (1 << TC_PLATFORM_COUNT) - 1;
	c->float_px = 16;
	c->float_alpha = 55;
	c->hide_commands = true;
	c->hide_bots = true;
	c->hide_links = false;
}

static char *cfg_path(void)
{
	return obs_module_config_path("ajustes.json");
}

void tc_config_load(void)
{
	struct tc_config c;
	tc_config_defaults(&c);
	char *p = cfg_path();
	obs_data_t *d = p ? obs_data_create_from_json_file_safe(p, "bak") : NULL;
	bfree(p);
	if (d) {
		obs_data_array_t *arr = obs_data_get_array(d, "canales");
		size_t n = obs_data_array_count(arr);
		for (size_t i = 0; i < n && c.num_ch < TC_MAX_CHANNELS; i++) {
			obs_data_t *it = obs_data_array_item(arr, i);
			int pl = plat_from(obs_data_get_string(it, "red"));
			const char *chn = obs_data_get_string(it, "canal");
			if (pl >= 0 && chn && *chn) {
				struct tc_channel_cfg *ch = &c.ch[c.num_ch++];
				ch->platform = pl;
				copy(ch->channel, sizeof(ch->channel), chn);
				ch->enabled = !obs_data_has_user_value(it, "activo") || obs_data_get_bool(it, "activo");
				copy(ch->key, sizeof(ch->key), obs_data_get_string(it, "clave"));
			}
			obs_data_release(it);
		}
		obs_data_array_release(arr);
#define GETS(key, field) \
	if (obs_data_has_user_value(d, key)) \
		copy(c.field, sizeof(c.field), obs_data_get_string(d, key));
#define GETB(key, field) \
	if (obs_data_has_user_value(d, key)) \
		c.field = obs_data_get_bool(d, key);
#define GETI(key, field, lo, hi) \
	if (obs_data_has_user_value(d, key)) \
		c.field = clampi(obs_data_get_int(d, key), lo, hi);
		GETS("estilo", style)
		GETS("fondo", background)
		GETI("tamano", font_px, 12, 40)
		GETI("max_mensajes", max_msgs, 1, 30)
		GETB("eventos", show_events)
		GETB("voz", voice_on)
		GETI("voz_modo", voice_mode, 0, 2)
		GETI("voz_velocidad", voice_rate, -10, 10)
		GETI("voz_volumen", voice_volume, 0, 100)
		GETB("voz_nombres", voice_names)
		GETS("voz_nombre", voice)
		GETI("panel_letra", panel_px, 10, 40)
		GETI("directo_letra", live_px, 12, 72)
		GETI("lectura_redes", prompt_mask, 0, (1 << TC_PLATFORM_COUNT) - 1)
		if (c.prompt_mask == 0xF) /* ajustes de antes de Starvios: 0xF eran todas */
			c.prompt_mask = (1 << TC_PLATFORM_COUNT) - 1;
		GETB("panel_diseno_escena", panel_scene)
		GETB("flotante_abierto", float_open)
		GETI("flotante_letra", float_px, 10, 72)
		GETI("flotante_opacidad", float_alpha, 0, 100)
		GETS("flotante_posicion", float_geom)
		GETB("ocultar_comandos", hide_commands)
		GETB("ocultar_bots", hide_bots)
		GETB("ocultar_enlaces", hide_links)
		GETS("palabras_bloqueadas", blocked_words)
		GETS("usuarios_silenciados", blocked_users)
		for (int i = 0; i < TC_PLATFORM_COUNT; i++) {
			char key[32];
			snprintf(key, sizeof(key), "mostrar_%s", plat_id[i]);
			if (obs_data_has_user_value(d, key))
				c.show_platform[i] = obs_data_get_bool(d, key);
		}
		obs_data_release(d);
	}
	pthread_mutex_lock(&mtx);
	cfg = c;
	loaded = true;
	pthread_mutex_unlock(&mtx);
}

void tc_config_get(struct tc_config *out)
{
	pthread_mutex_lock(&mtx);
	if (!loaded) {
		tc_config_defaults(&cfg);
		loaded = true;
	}
	*out = cfg;
	pthread_mutex_unlock(&mtx);
}

static void save(const struct tc_config *c)
{
	obs_data_t *d = obs_data_create();
	obs_data_array_t *arr = obs_data_array_create();
	for (int i = 0; i < c->num_ch && i < TC_MAX_CHANNELS; i++) {
		const struct tc_channel_cfg *ch = &c->ch[i];
		if (ch->platform < 0 || ch->platform >= TC_PLATFORM_COUNT || !ch->channel[0])
			continue;
		obs_data_t *it = obs_data_create();
		obs_data_set_string(it, "red", plat_id[ch->platform]);
		obs_data_set_string(it, "canal", ch->channel);
		obs_data_set_bool(it, "activo", ch->enabled);
		if (ch->key[0])
			obs_data_set_string(it, "clave", ch->key);
		obs_data_array_push_back(arr, it);
		obs_data_release(it);
	}
	obs_data_set_array(d, "canales", arr);
	obs_data_array_release(arr);
	obs_data_set_string(d, "estilo", c->style);
	obs_data_set_string(d, "fondo", c->background);
	obs_data_set_int(d, "tamano", c->font_px);
	obs_data_set_int(d, "max_mensajes", c->max_msgs);
	obs_data_set_bool(d, "eventos", c->show_events);
	obs_data_set_bool(d, "voz", c->voice_on);
	obs_data_set_int(d, "voz_modo", c->voice_mode);
	obs_data_set_int(d, "voz_velocidad", c->voice_rate);
	obs_data_set_int(d, "voz_volumen", c->voice_volume);
	obs_data_set_bool(d, "voz_nombres", c->voice_names);
	obs_data_set_string(d, "voz_nombre", c->voice);
	obs_data_set_int(d, "panel_letra", c->panel_px);
	obs_data_set_int(d, "directo_letra", c->live_px);
	obs_data_set_int(d, "lectura_redes", c->prompt_mask);
	obs_data_set_bool(d, "panel_diseno_escena", c->panel_scene);
	obs_data_set_bool(d, "flotante_abierto", c->float_open);
	obs_data_set_int(d, "flotante_letra", c->float_px);
	obs_data_set_int(d, "flotante_opacidad", c->float_alpha);
	obs_data_set_string(d, "flotante_posicion", c->float_geom);
	obs_data_set_bool(d, "ocultar_comandos", c->hide_commands);
	obs_data_set_bool(d, "ocultar_bots", c->hide_bots);
	obs_data_set_bool(d, "ocultar_enlaces", c->hide_links);
	obs_data_set_string(d, "palabras_bloqueadas", c->blocked_words);
	obs_data_set_string(d, "usuarios_silenciados", c->blocked_users);
	for (int i = 0; i < TC_PLATFORM_COUNT; i++) {
		char key[32];
		snprintf(key, sizeof(key), "mostrar_%s", plat_id[i]);
		obs_data_set_bool(d, key, c->show_platform[i]);
	}
	char *dir = obs_module_config_path("");
	if (dir) {
		os_mkdirs(dir);
		bfree(dir);
	}
	char *p = cfg_path();
	if (p && !obs_data_save_json_safe(d, p, "tmp", "bak"))
		blog(LOG_WARNING, "[TotalChatron] no se pudieron guardar los ajustes");
	bfree(p);
	obs_data_release(d);
}

static void set(const struct tc_config *in, bool persist)
{
	struct tc_config c = *in;
	/* textos siempre terminados y valores en rango */
	c.style[sizeof(c.style) - 1] = c.background[sizeof(c.background) - 1] = 0;
	c.blocked_words[sizeof(c.blocked_words) - 1] = c.blocked_users[sizeof(c.blocked_users) - 1] = 0;
	c.num_ch = clampi(c.num_ch, 0, TC_MAX_CHANNELS);
	for (int i = 0; i < c.num_ch; i++) {
		c.ch[i].channel[sizeof(c.ch[i].channel) - 1] = 0;
		c.ch[i].key[sizeof(c.ch[i].key) - 1] = 0;
	}
	c.font_px = clampi(c.font_px, 12, 40);
	c.max_msgs = clampi(c.max_msgs, 1, 30);
	c.voice_mode = clampi(c.voice_mode, 0, 2);
	c.voice_rate = clampi(c.voice_rate, -10, 10);
	c.voice_volume = clampi(c.voice_volume, 0, 100);
	c.panel_px = clampi(c.panel_px, 10, 40);
	c.live_px = clampi(c.live_px, 12, 72);
	c.prompt_mask = clampi(c.prompt_mask, 0, (1 << TC_PLATFORM_COUNT) - 1);
	c.float_px = clampi(c.float_px, 10, 72);
	c.float_alpha = clampi(c.float_alpha, 0, 100);
	c.float_geom[sizeof(c.float_geom) - 1] = 0;
	pthread_mutex_lock(&mtx);
	cfg = c;
	loaded = true;
	pthread_mutex_unlock(&mtx);
	if (persist)
		save(&c);
}

void tc_config_set(const struct tc_config *in)
{
	set(in, true);
}

void tc_config_set_temp(const struct tc_config *in)
{
	set(in, false);
}

void tc_config_block_user(const char *user)
{
	if (!user || !*user)
		return;
	struct tc_config c;
	tc_config_get(&c);
	char low[128];
	size_t i = 0;
	for (; user[i] && i < sizeof(low) - 1; i++)
		low[i] = (char)tolower((unsigned char)user[i]);
	low[i] = 0;
	size_t len = strlen(c.blocked_users);
	if (len + strlen(low) + 2 >= sizeof(c.blocked_users))
		return;
	if (len)
		strcat(c.blocked_users, ",");
	strcat(c.blocked_users, low);
	tc_config_set(&c);
}
