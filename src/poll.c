/* TotalChatron by DarthPoti - encuestas multired
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Una encuesta abierta a la vez. Se vota desde cualquier red escribiendo el
 * numero de la opcion (o su texto) en el chat; cada persona tiene un voto y
 * puede cambiarlo mientras siga abierta. No escribe nada en los chats: no
 * hace falta iniciar sesion en ninguna red. */
#include <obs-module.h>
#include <util/threading.h>
#include <util/platform.h>
#include <util/bmem.h>
#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include "poll.h"

struct voter {
	uint64_t hash; /* 0 = libre */
	int8_t option, platform;
};

static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static struct tc_ui_poll poll;
static uint64_t ends_ns; /* 0 = sin limite */
static struct voter *voters;
static size_t voters_cap, voters_num;
static char opt_low[TC_POLL_MAX][80];

static uint64_t hash_str(uint64_t h, const char *s)
{
	for (; s && *s; s++)
		h = (h ^ (unsigned char)tolower((unsigned char)*s)) * 1099511628211ULL;
	return h;
}

static void lower_trim(char *dst, size_t n, const char *src)
{
	while (*src && isspace((unsigned char)*src))
		src++;
	size_t i = 0;
	for (; src[i] && i < n - 1; i++)
		dst[i] = (char)tolower((unsigned char)src[i]);
	while (i && isspace((unsigned char)dst[i - 1]))
		i--;
	dst[i] = 0;
}

static void copy(char *dst, size_t n, const char *src)
{
	snprintf(dst, n, "%s", src ? src : "");
}

static int64_t now_ms(void)
{
	return (int64_t)time(NULL) * 1000;
}

/* con mtx */
static void close_if_due(void)
{
	if (poll.state == TC_POLL_OPEN && ends_ns && os_gettime_ns() >= ends_ns) {
		poll.state = TC_POLL_CLOSED;
		poll.closed_ms = now_ms();
		poll.rev++;
	}
}

static void voters_reset(void)
{
	bfree(voters);
	voters = NULL;
	voters_cap = voters_num = 0;
}

/* con mtx; devuelve la casilla del votante (nueva con option -1) */
static struct voter *voter_slot(uint64_t h)
{
	if (!h)
		h = 1;
	if ((voters_num + 1) * 2 > voters_cap) {
		size_t cap = voters_cap ? voters_cap * 2 : 1024;
		struct voter *nv = bzalloc(sizeof(*nv) * cap);
		for (size_t i = 0; i < voters_cap; i++) {
			if (!voters[i].hash)
				continue;
			size_t j = voters[i].hash & (cap - 1);
			while (nv[j].hash)
				j = (j + 1) & (cap - 1);
			nv[j] = voters[i];
		}
		bfree(voters);
		voters = nv;
		voters_cap = cap;
	}
	size_t j = h & (voters_cap - 1);
	while (voters[j].hash && voters[j].hash != h)
		j = (j + 1) & (voters_cap - 1);
	if (!voters[j].hash) {
		voters[j].hash = h;
		voters[j].option = -1;
		voters_num++;
	}
	return &voters[j];
}

bool tc_poll_start(const char *question, const char *const *options, int n, int seconds)
{
	int k = 0;
	struct tc_ui_poll p;
	memset(&p, 0, sizeof(p));
	for (int i = 0; i < n && k < TC_POLL_MAX; i++) {
		char t[80];
		lower_trim(t, sizeof(t), options[i] ? options[i] : "");
		if (!*t)
			continue;
		const char *o = options[i];
		while (isspace((unsigned char)*o))
			o++;
		copy(p.options[k], sizeof(p.options[k]), o);
		size_t l = strlen(p.options[k]);
		while (l && isspace((unsigned char)p.options[k][l - 1]))
			p.options[k][--l] = 0;
		k++;
	}
	if (k < 2)
		return false;
	copy(p.question, sizeof(p.question), question);
	p.num_options = k;
	p.state = TC_POLL_OPEN;
	p.duration = seconds > 0 ? seconds : 0;
	pthread_mutex_lock(&mtx);
	p.rev = poll.rev + 1;
	poll = p;
	for (int i = 0; i < k; i++)
		lower_trim(opt_low[i], sizeof(opt_low[i]), poll.options[i]);
	ends_ns = seconds > 0 ? os_gettime_ns() + (uint64_t)seconds * 1000000000ULL : 0;
	voters_reset();
	pthread_mutex_unlock(&mtx);
	blog(LOG_INFO, "[TotalChatron] encuesta abierta: %d opciones, %d s", k, seconds);
	return true;
}

void tc_poll_stop(void)
{
	pthread_mutex_lock(&mtx);
	if (poll.state == TC_POLL_OPEN) {
		poll.state = TC_POLL_CLOSED;
		poll.closed_ms = now_ms();
		poll.rev++;
	}
	pthread_mutex_unlock(&mtx);
}

void tc_poll_clear(void)
{
	pthread_mutex_lock(&mtx);
	uint32_t rev = poll.rev;
	memset(&poll, 0, sizeof(poll));
	poll.rev = rev + 1;
	ends_ns = 0;
	voters_reset();
	pthread_mutex_unlock(&mtx);
}

void tc_poll_get(struct tc_ui_poll *out)
{
	pthread_mutex_lock(&mtx);
	close_if_due();
	*out = poll;
	if (poll.state == TC_POLL_OPEN && ends_ns) {
		uint64_t now = os_gettime_ns();
		out->seconds_left = now >= ends_ns ? 0 : (int)((ends_ns - now + 999999999ULL) / 1000000000ULL);
	} else {
		out->seconds_left = -1;
	}
	pthread_mutex_unlock(&mtx);
}

/* Numero de opcion (0..n-1) de un mensaje, o -1 si no es un voto */
static int parse_vote(const char *text, int n)
{
	char t[100];
	lower_trim(t, sizeof(t), text ? text : "");
	const char *s = t;
	if (*s == '!' || *s == '#')
		s++;
	static const char *words[] = {"votar ", "voto ", "vote ", "votar", "voto", "vote"};
	for (size_t i = 0; i < sizeof(words) / sizeof(*words); i++) {
		size_t l = strlen(words[i]);
		if (!strncmp(s, words[i], l) && (words[i][l - 1] == ' ' || isdigit((unsigned char)s[l]))) {
			s += l;
			break;
		}
	}
	while (*s == ' ')
		s++;
	if (s[0] >= '1' && s[0] <= '9' && (!s[1] || s[1] == ' ' || s[1] == '.' || s[1] == ')')) {
		/* "2", "2 la verde", "2." (el resto da igual si es corto) */
		int v = s[0] - '1';
		if (v < n && (!s[1] || strlen(s) <= 24))
			return v;
		return -1;
	}
	if (s != t) /* "!votar <texto>" o "!<texto>" */
		for (int i = 0; i < n; i++)
			if (*opt_low[i] && !strcmp(s, opt_low[i]))
				return i;
	for (int i = 0; i < n; i++)
		if (*opt_low[i] && !strcmp(t, opt_low[i]))
			return i;
	return -1;
}

void tc_poll_message(const tc_msg_t *m)
{
	if (!m || m->kind != TC_EV_CHAT || !m->text || m->platform < 0 || m->platform >= TC_PLATFORM_COUNT)
		return;
	if (strlen(m->text) > 90)
		return;
	pthread_mutex_lock(&mtx);
	close_if_due();
	if (poll.state != TC_POLL_OPEN) {
		pthread_mutex_unlock(&mtx);
		return;
	}
	int v = parse_vote(m->text, poll.num_options);
	if (v >= 0) {
		uint64_t h = 1469598103934665603ULL ^ (uint64_t)(m->platform + 1) * 0x9E3779B97F4A7C15ULL;
		h = hash_str(h, m->user_id && *m->user_id ? m->user_id : m->user);
		if (m->flags & TC_F_TEST) /* mensajes de prueba: cada uno vota como alguien nuevo */
			h ^= os_gettime_ns() * 0x9E3779B97F4A7C15ULL;
		struct voter *w = voter_slot(h);
		if (w->option != v) {
			if (w->option >= 0)
				poll.votes[w->option][w->platform]--;
			else
				poll.total++;
			w->option = (int8_t)v;
			w->platform = (int8_t)m->platform;
			poll.votes[v][m->platform]++;
			poll.rev++;
		}
	}
	pthread_mutex_unlock(&mtx);
}

void tc_poll_shutdown(void)
{
	pthread_mutex_lock(&mtx);
	voters_reset();
	pthread_mutex_unlock(&mtx);
}
