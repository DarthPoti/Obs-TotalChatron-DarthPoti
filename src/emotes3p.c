/* TotalChatron by DarthPoti - emotes de 7TV, BetterTTV y FrankerFaceZ
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Los emotes de estas webs no vienen en el chat: son palabras sueltas
 * («KEKW», «catJAM»...) que sus extensiones cambian por imagen. Aqui se
 * descargan las listas publicas (globales y las del canal, sin cuenta) y,
 * en cada mensaje de Twitch o Kick, cada palabra que coincide se convierte
 * en emote. Animados: GIF (lo que OBS y el panel saben animar). */
#include "emotes3p.h"
#include "http.h"
#include "version.h"
#include <obs-data.h>
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <util/threading.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#define MAX_SETS 16

struct emote_set {
	int platform;
	char channel[128]; /* "" = globales */
	obs_data_t *map;   /* codigo -> url */
	bool loading;
};

static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static struct emote_set sets[MAX_SETS];
static int num_sets;
static volatile long shutting_down;

static bool disabled(void)
{
	const char *e = getenv("TOTALCHATRON_SIN_EMOTES3P"); /* pruebas */
	return e && *e;
}

static obs_data_t *get_json_array(const char *url, const char *key_wrap)
{
	long status = 0;
	char *body = tc_http("GET", url, "Accept: application/json\r\nUser-Agent: " TC_USER_AGENT, NULL, &status);
	obs_data_t *d = NULL;
	if (status == 200 && body) {
		if (key_wrap) {
			struct dstr w = {0};
			dstr_printf(&w, "{\"%s\":%s}", key_wrap, body);
			d = obs_data_create_from_json(w.array);
			dstr_free(&w);
		} else {
			d = obs_data_create_from_json(body);
		}
	}
	bfree(body);
	return d;
}

/* 7TV: la lista de emotes de un set (global o del usuario) */
static void add_7tv_emotes(obs_data_t *map, obs_data_array_t *arr)
{
	size_t n = arr ? obs_data_array_count(arr) : 0;
	for (size_t i = 0; i < n; i++) {
		obs_data_t *e = obs_data_array_item(arr, i);
		obs_data_t *data = obs_data_get_obj(e, "data");
		obs_data_t *host = data ? obs_data_get_obj(data, "host") : NULL;
		const char *name = obs_data_get_string(e, "name");
		const char *base = host ? obs_data_get_string(host, "url") : NULL;
		if (name && *name && base && *base) {
			/* GIF si lo hay (animado o no); si no, PNG o WebP */
			const char *pick = NULL;
			obs_data_array_t *files = obs_data_get_array(host, "files");
			size_t nf = files ? obs_data_array_count(files) : 0;
			bool gif = false, png = false, webp = false;
			for (size_t k = 0; k < nf; k++) {
				obs_data_t *f = obs_data_array_item(files, k);
				const char *fn = obs_data_get_string(f, "name");
				gif |= !strcmp(fn, "2x.gif");
				png |= !strcmp(fn, "2x.png");
				webp |= !strcmp(fn, "2x.webp");
				obs_data_release(f);
			}
			obs_data_array_release(files);
			pick = gif ? "2x.gif" : png ? "2x.png" : webp ? "2x.webp" : NULL;
			if (pick) {
				struct dstr u = {0};
				dstr_printf(&u, "%s%s/%s", strncmp(base, "//", 2) ? "" : "https:", base, pick);
				obs_data_set_string(map, name, u.array);
				dstr_free(&u);
			}
		}
		obs_data_release(host);
		obs_data_release(data);
		obs_data_release(e);
	}
}

/* BTTV (y FFZ a traves de la cache de BTTV) */
static void add_bttv_emotes(obs_data_t *map, obs_data_array_t *arr, bool ffz)
{
	size_t n = arr ? obs_data_array_count(arr) : 0;
	for (size_t i = 0; i < n; i++) {
		obs_data_t *e = obs_data_array_item(arr, i);
		const char *code = obs_data_get_string(e, "code");
		if (code && *code && !obs_data_has_user_value(map, code)) {
			struct dstr u = {0};
			if (ffz) {
				obs_data_t *im = obs_data_get_obj(e, "images");
				const char *x2 = im ? obs_data_get_string(im, "2x") : NULL;
				const char *x1 = im ? obs_data_get_string(im, "1x") : NULL;
				dstr_copy(&u, x2 && *x2 ? x2 : x1 ? x1 : "");
				obs_data_release(im);
			} else {
				dstr_printf(&u, "https://cdn.betterttv.net/emote/%s/2x", obs_data_get_string(e, "id"));
			}
			if (u.len)
				obs_data_set_string(map, code, u.array);
			dstr_free(&u);
		}
		obs_data_release(e);
	}
}

static obs_data_t *load_global(void)
{
	obs_data_t *map = obs_data_create();
	obs_data_t *d = get_json_array("https://7tv.io/v3/emote-sets/global", NULL);
	if (d) {
		obs_data_array_t *a = obs_data_get_array(d, "emotes");
		add_7tv_emotes(map, a);
		obs_data_array_release(a);
		obs_data_release(d);
	}
	d = get_json_array("https://api.betterttv.net/3/cached/emotes/global", "a");
	if (d) {
		obs_data_array_t *a = obs_data_get_array(d, "a");
		add_bttv_emotes(map, a, false);
		obs_data_array_release(a);
		obs_data_release(d);
	}
	d = get_json_array("https://api.betterttv.net/3/cached/frankerfacez/emotes/global", "a");
	if (d) {
		obs_data_array_t *a = obs_data_get_array(d, "a");
		add_bttv_emotes(map, a, true);
		obs_data_array_release(a);
		obs_data_release(d);
	}
	return map;
}

static obs_data_t *load_channel(int platform, const char *pid)
{
	obs_data_t *map = obs_data_create();
	struct dstr url = {0};
	dstr_printf(&url, "https://7tv.io/v3/users/%s/%s", platform == TC_KICK ? "kick" : "twitch", pid);
	obs_data_t *d = get_json_array(url.array, NULL);
	if (d) {
		obs_data_t *set = obs_data_get_obj(d, "emote_set");
		obs_data_array_t *a = set ? obs_data_get_array(set, "emotes") : NULL;
		add_7tv_emotes(map, a);
		obs_data_array_release(a);
		obs_data_release(set);
		obs_data_release(d);
	}
	if (platform == TC_TWITCH) {
		dstr_printf(&url, "https://api.betterttv.net/3/cached/users/twitch/%s", pid);
		d = get_json_array(url.array, NULL);
		if (d) {
			obs_data_array_t *a = obs_data_get_array(d, "channelEmotes");
			add_bttv_emotes(map, a, false);
			obs_data_array_release(a);
			a = obs_data_get_array(d, "sharedEmotes");
			add_bttv_emotes(map, a, false);
			obs_data_array_release(a);
			obs_data_release(d);
		}
		dstr_printf(&url, "https://api.betterttv.net/3/cached/frankerfacez/users/twitch/%s", pid);
		d = get_json_array(url.array, "a");
		if (d) {
			obs_data_array_t *a = obs_data_get_array(d, "a");
			add_bttv_emotes(map, a, true);
			obs_data_array_release(a);
			obs_data_release(d);
		}
	}
	dstr_free(&url);
	return map;
}

struct job {
	int platform;
	char channel[128];
	char pid[64];
};

static void *loader(void *arg)
{
	struct job *j = arg;
	os_set_thread_name("totalchatron-emotes");
	obs_data_t *map = j->channel[0] ? load_channel(j->platform, j->pid) : load_global();
	size_t count = 0;
	for (obs_data_item_t *it = obs_data_first(map); it; obs_data_item_next(&it))
		count++;
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < num_sets; i++)
		if (sets[i].platform == j->platform && !strcmp(sets[i].channel, j->channel)) {
			obs_data_release(sets[i].map);
			sets[i].map = os_atomic_load_long(&shutting_down) ? NULL : map;
			if (!sets[i].map)
				obs_data_release(map);
			sets[i].loading = false;
			map = NULL;
			break;
		}
	pthread_mutex_unlock(&mtx);
	obs_data_release(map);
	blog(LOG_INFO, "[TotalChatron] emotes 7TV/BTTV/FFZ %s%s: %zu", j->channel[0] ? "de " : "globales",
	     j->channel, count);
	bfree(j);
	return NULL;
}

static void request(int platform, const char *channel, const char *pid)
{
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < num_sets; i++)
		if (sets[i].platform == platform && !strcmp(sets[i].channel, channel)) {
			pthread_mutex_unlock(&mtx);
			return;
		}
	if (num_sets >= MAX_SETS) {
		pthread_mutex_unlock(&mtx);
		return;
	}
	struct emote_set *s = &sets[num_sets++];
	memset(s, 0, sizeof(*s));
	s->platform = platform;
	snprintf(s->channel, sizeof(s->channel), "%s", channel);
	s->loading = true;
	pthread_mutex_unlock(&mtx);
	struct job *j = bzalloc(sizeof(*j));
	j->platform = platform;
	snprintf(j->channel, sizeof(j->channel), "%s", channel);
	snprintf(j->pid, sizeof(j->pid), "%s", pid ? pid : "");
	pthread_t th;
	if (pthread_create(&th, NULL, loader, j) == 0)
		pthread_detach(th);
	else
		bfree(j);
}

void tc_emotes3p_channel(int platform, const char *channel, const char *platform_user_id)
{
	if (disabled() || !channel || !platform_user_id || !*platform_user_id)
		return;
	if (platform != TC_TWITCH && platform != TC_KICK)
		return;
	request(-1, "", NULL); /* globales (una vez) */
	request(platform, channel, platform_user_id);
}

static const char *lookup(int platform, const char *channel, const char *code)
{
	const char *url = NULL;
	for (int i = 0; i < num_sets && !url; i++) {
		struct emote_set *s = &sets[i];
		if (!s->map || s->platform != platform || strcmp(s->channel, channel))
			continue;
		if (obs_data_has_user_value(s->map, code))
			url = obs_data_get_string(s->map, code);
	}
	for (int i = 0; i < num_sets && !url; i++)
		if (sets[i].map && sets[i].platform == -1 && obs_data_has_user_value(sets[i].map, code))
			url = obs_data_get_string(sets[i].map, code);
	return url;
}

static bool overlaps(const tc_msg_t *m, size_t start, size_t len)
{
	for (size_t i = 0; i < m->num_emotes; i++) {
		size_t s = m->emotes[i].start, e = s + m->emotes[i].len;
		if (start < e && s < start + len)
			return true;
	}
	return false;
}

static int cmp_emote(const void *a, const void *b)
{
	const tc_emote_t *x = a, *y = b;
	return x->start < y->start ? -1 : x->start > y->start;
}

void tc_emotes3p_apply(tc_msg_t *m)
{
	if (!m->text || !m->channel || (m->platform != TC_TWITCH && m->platform != TC_KICK))
		return;
	if (m->kind != TC_EV_CHAT && m->kind != TC_EV_NOTICE && m->kind != TC_EV_PAID)
		return;
	bool added = false;
	pthread_mutex_lock(&mtx);
	if (num_sets) {
		const char *t = m->text;
		size_t i = 0, n = strlen(t);
		while (i < n) {
			while (i < n && t[i] == ' ')
				i++;
			size_t st = i;
			while (i < n && t[i] != ' ')
				i++;
			size_t len = i - st;
			if (len == 0 || len >= 100 || overlaps(m, st, len))
				continue;
			char word[100];
			memcpy(word, t + st, len);
			word[len] = 0;
			const char *url = lookup(m->platform, m->channel, word);
			if (url && *url) {
				tc_msg_add_emote(m, st, len, url);
				added = true;
			}
		}
	}
	pthread_mutex_unlock(&mtx);
	if (added && m->num_emotes > 1)
		qsort(m->emotes, m->num_emotes, sizeof(tc_emote_t), cmp_emote);
}

void tc_emotes3p_shutdown(void)
{
	os_atomic_set_long(&shutting_down, 1);
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < num_sets; i++)
		obs_data_release(sets[i].map);
	memset(sets, 0, sizeof(sets));
	num_sets = 0;
	pthread_mutex_unlock(&mtx);
}
