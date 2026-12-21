/* TotalChatron by DarthPoti - ciclo de vida de los conectores
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "conn-internal.h"
#include "emotes3p.h"
#include <util/bmem.h>
#include <util/base.h>
#include <util/platform.h>
#include <string.h>

const char *tc_platform_name(tc_platform_t p)
{
	switch (p) {
	case TC_TWITCH:
		return "Twitch";
	case TC_KICK:
		return "Kick";
	case TC_YOUTUBE:
		return "YouTube";
	case TC_TIKTOK:
		return "TikTok";
	case TC_STARVIOS:
		return "Starvios";
	default:
		return "?";
	}
}

void tc_msg_free(tc_msg_t *m)
{
	bfree(m->id);
	bfree(m->user);
	bfree(m->user_id);
	bfree(m->color);
	bfree(m->text);
	bfree(m->amount_text);
	bfree(m->target_id);
	bfree(m->status_text);
	for (size_t i = 0; i < m->num_emotes; i++)
		bfree(m->emotes[i].url);
	bfree(m->emotes);
	memset(m, 0, sizeof(*m));
}

void tc_msg_add_emote(tc_msg_t *m, size_t start, size_t len, const char *url)
{
	m->emotes = brealloc(m->emotes, sizeof(tc_emote_t) * (m->num_emotes + 1));
	m->emotes[m->num_emotes].start = start;
	m->emotes[m->num_emotes].len = len;
	m->emotes[m->num_emotes].url = bstrdup(url);
	m->num_emotes++;
}

char *tc_strndup(const char *s, size_t n)
{
	char *r = bmalloc(n + 1);
	memcpy(r, s, n);
	r[n] = 0;
	return r;
}

char *tc_extract_between(const char *hay, const char *prefix, char end)
{
	if (!hay)
		return NULL;
	const char *p = strstr(hay, prefix);
	if (!p)
		return NULL;
	p += strlen(prefix);
	const char *e = strchr(p, end);
	if (!e)
		return NULL;
	return tc_strndup(p, (size_t)(e - p));
}

static void conn_release(tc_conn_t *c)
{
	if (os_atomic_dec_long(&c->refs) == 0) {
		pthread_mutex_destroy(&c->mtx);
		bfree(c->channel);
		bfree(c->key);
		bfree(c);
	}
}

void tc_conn_emit(tc_conn_t *c, tc_msg_t *m)
{
	m->platform = c->platform;
	m->channel = c->channel;
	tc_emotes3p_apply(m);
	pthread_mutex_lock(&c->mtx);
	if (!tc_conn_stopping(c) && c->cb)
		c->cb(c->data, m);
	pthread_mutex_unlock(&c->mtx);
}

void tc_conn_status(tc_conn_t *c, tc_status_t st, const char *text)
{
	tc_msg_t m = {0};
	m.kind = TC_EV_STATUS;
	m.status = st;
	m.status_text = text ? bstrdup(text) : NULL;
	blog(st == TC_ST_ERROR ? LOG_WARNING : LOG_INFO, "[TotalChatron] %s/%s: %s", tc_platform_name(c->platform),
	     c->channel, text ? text : "");
	tc_conn_emit(c, &m);
	tc_msg_free(&m);
}

void tc_conn_viewers(tc_conn_t *c, long long n)
{
	tc_msg_t m = {0};
	m.kind = TC_EV_VIEWERS;
	m.amount = (double)n;
	tc_conn_emit(c, &m);
}

bool tc_conn_sleep(tc_conn_t *c, int ms)
{
	while (ms > 0 && !tc_conn_stopping(c)) {
		int step = ms > 100 ? 100 : ms;
		os_sleep_ms(step);
		ms -= step;
	}
	return !tc_conn_stopping(c);
}

void tc_conn_set_ws(tc_conn_t *c, tc_ws_t *ws)
{
	pthread_mutex_lock(&c->mtx);
	c->ws = ws;
	if (ws && tc_conn_stopping(c))
		tc_ws_abort(ws);
	pthread_mutex_unlock(&c->mtx);
}

static void *conn_thread(void *arg)
{
	tc_conn_t *c = arg;
	os_set_thread_name("totalchatron-conn");
	switch (c->platform) {
	case TC_TWITCH:
		tc_run_twitch(c);
		break;
	case TC_KICK:
		tc_run_kick(c);
		break;
	case TC_YOUTUBE:
		tc_run_youtube(c);
		break;
	case TC_TIKTOK:
		tc_run_tiktok(c);
		break;
	case TC_STARVIOS:
		tc_run_starvios(c);
		break;
	default:
		break;
	}
	conn_release(c);
	return NULL;
}

tc_conn_t *tc_conn_start(tc_platform_t p, const char *channel, const char *key, tc_msg_cb cb, void *data)
{
	tc_conn_t *c = bzalloc(sizeof(*c));
	c->platform = p;
	c->channel = bstrdup(channel);
	c->key = key && *key ? bstrdup(key) : NULL;
	c->cb = cb;
	c->data = data;
	c->refs = 2; /* quien lo arranca + el hilo */
	pthread_mutex_init(&c->mtx, NULL);
	pthread_t th;
	if (pthread_create(&th, NULL, conn_thread, c) != 0) {
		conn_release(c);
		conn_release(c);
		return NULL;
	}
	pthread_detach(th);
	return c;
}

void tc_conn_stop(tc_conn_t *c)
{
	if (!c)
		return;
	pthread_mutex_lock(&c->mtx);
	os_atomic_set_long(&c->stop, 1);
	c->cb = NULL;
	if (c->ws)
		tc_ws_abort(c->ws);
	pthread_mutex_unlock(&c->mtx);
	conn_release(c);
}
