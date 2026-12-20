/* TotalChatron by DarthPoti - chat y alertas de Starvios (API oficial de Starvios Apps)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Starvios tiene una API oficial de lectura (https://starvios.com/apps/docs):
 * https://starvios.com/api/public/dev/v1 con una clave "stv_..." que cada
 * streamer crea en su panel de desarrollador (starvios.com/apps/developers).
 * Una app sin publicar solo puede leer el canal de quien la creo, que es
 * justo lo que hace falta para tu propio chat. La clave se queda en el
 * ordenador del usuario (ajustes.json), nunca va en el plugin.
 *
 * No hay WebSocket: se pregunta cada pocos segundos. Limite de la API:
 * 30 peticiones/minuto por clave; aqui se usan unas 24 (chat cada 4 s,
 * alertas cada 8 s, canal cada 60 s) y se respeta Retry-After en un 429. */
#include "conn-internal.h"
#include "http.h"
#include "version.h"
#include <obs-data.h>
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <time.h>

#define SV_API "https://starvios.com/api/public/dev/v1"
#define SV_CHAT_MS 4000
#define SV_ALERTS_MS 8000
#define SV_OFFLINE_MS 20000
#define SV_INITIAL_MSGS 15 /* al conectar, los ultimos mensajes del directo */

/* Recuerda los ultimos ids vistos para no repetir lo que llega con el mismo since */
#define SV_SEEN 256
struct sv_seen {
	char *ids[SV_SEEN];
	int pos;
};

static bool seen_has(struct sv_seen *s, const char *id)
{
	for (int i = 0; i < SV_SEEN; i++)
		if (s->ids[i] && !strcmp(s->ids[i], id))
			return true;
	return false;
}

static void seen_add(struct sv_seen *s, const char *id)
{
	bfree(s->ids[s->pos]);
	s->ids[s->pos] = bstrdup(id);
	s->pos = (s->pos + 1) % SV_SEEN;
}

static void seen_free(struct sv_seen *s)
{
	for (int i = 0; i < SV_SEEN; i++)
		bfree(s->ids[i]);
	memset(s, 0, sizeof(*s));
}

/* "@usuario", "starvios.com/usuario" o "https://starvios.com/live/usuario" -> usuario */
static void sv_username(const char *in, char *out, size_t n)
{
	const char *p = in;
	const char *slash = strrchr(p, '/');
	if (slash && slash[1])
		p = slash + 1;
	size_t k = 0;
	for (; *p && k < n - 1; p++) {
		if (*p == '@' || *p == ' ')
			continue;
		if (*p == '?' || *p == '#')
			break;
		out[k++] = (char)tolower((unsigned char)*p);
	}
	out[k] = 0;
}

static void iso_now(char *out, size_t n)
{
	time_t t = time(NULL);
	struct tm tmv;
#ifdef _WIN32
	gmtime_s(&tmv, &t);
#else
	gmtime_r(&t, &tmv);
#endif
	strftime(out, n, "%Y-%m-%dT%H:%M:%SZ", &tmv);
}

struct sv_resp {
	long status;
	int retry_s; /* Retry-After en un 429 */
	obs_data_t *d;
	char *raw; /* respuesta tal cual (bfree) */
};

static struct sv_resp sv_get(tc_conn_t *c, const char *path, const char *since)
{
	struct sv_resp r = {0};
	struct dstr url = {0}, head = {0};
	const char *api = getenv("TOTALCHATRON_STARVIOS_API"); /* pruebas con un servidor falso */
	dstr_printf(&url, "%s%s", api && *api ? api : SV_API, path);
	if (since && *since) {
		char *enc = tc_url_encode(since);
		dstr_catf(&url, "?since=%s", enc);
		bfree(enc);
	}
	dstr_printf(&head, "Authorization: Bearer %s\r\nAccept: application/json\r\nUser-Agent: %s", c->key ? c->key : "",
		    TC_USER_AGENT);
	size_t len = 0;
	char *retry = NULL;
	char *body = tc_http_ex("GET", url.array, head.array, NULL, &r.status, &len, "Retry-After", &retry);
	if (retry) {
		r.retry_s = atoi(retry);
		bfree(retry);
	}
	if (body && *body == '{')
		r.d = obs_data_create_from_json(body);
	r.raw = body;
	dstr_free(&url);
	dstr_free(&head);
	return r;
}

/* Texto del error de la API ({"error": "codigo", "message": "texto"}) */
static void sv_error_text(struct sv_resp *r, char *out, size_t n)
{
	const char *code = r->d ? obs_data_get_string(r->d, "error") : "";
	if (r->status == 0)
		snprintf(out, n, "Sin conexion con Starvios");
	else if (r->status == 401)
		snprintf(out, n, "Clave de Starvios no valida o revocada: crea otra en starvios.com/apps/developers");
	else if (r->status == 403 && !strcmp(code, "channel_not_connected"))
		snprintf(out, n, "Conecta tu app de Starvios a tu canal en starvios.com/apps/developers");
	else if (r->status == 403)
		snprintf(out, n, "Tu app de Starvios solo puede leer tu propio canal (o le falta el permiso de chat)");
	else if (r->status == 404)
		snprintf(out, n, "El canal de Starvios no existe");
	else
		snprintf(out, n, "Starvios respondio HTTP %ld", r->status);
}

/* ":codigo:" -> emote con imagen (el texto se queda con :codigo:) */
static void sv_emotes(tc_msg_t *m, obs_data_t *emotes)
{
	if (!emotes || !m->text)
		return;
	const char *t = m->text;
	const char *p = t;
	while ((p = strchr(p, ':')) != NULL) {
		const char *e = strchr(p + 1, ':');
		if (!e)
			break;
		size_t clen = (size_t)(e - p - 1);
		bool ok = clen > 0 && clen < 64;
		for (const char *q = p + 1; ok && q < e; q++)
			if (!(isalnum((unsigned char)*q) || *q == '_' || *q == '-'))
				ok = false;
		if (!ok) {
			p = e; /* puede ser el inicio del siguiente */
			continue;
		}
		char code[64];
		memcpy(code, p + 1, clen);
		code[clen] = 0;
		obs_data_t *em = obs_data_get_obj(emotes, code);
		const char *url = em ? obs_data_get_string(em, "url") : NULL;
		if (url && *url) {
			tc_msg_add_emote(m, (size_t)(p - t), clen + 2, url);
			p = e + 1;
		} else {
			p = e;
		}
		obs_data_release(em);
	}
}

/* obs_data no lee arrays de textos (["owner","moderator"]): las insignias se
 * buscan a mano en la respuesta, justo detras del id de cada mensaje. */
/* Busca "id": "<id>" (con o sin espacios) y devuelve lo que sigue */
static const char *sv_find_id(const char *raw, const char *id)
{
	size_t il = strlen(id);
	for (const char *p = strstr(raw, "\"id\""); p; p = strstr(p + 4, "\"id\"")) {
		const char *q = p + 4;
		while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')
			q++;
		if (*q++ != ':')
			continue;
		while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')
			q++;
		if (*q == '"' && !strncmp(q + 1, id, il) && q[1 + il] == '"')
			return q + 2 + il;
	}
	return NULL;
}

static uint32_t sv_badges_raw(const char *raw, const char *id)
{
	if (!raw || !id || !*id)
		return 0;
	const char *p = sv_find_id(raw, id);
	if (!p)
		return 0;
	const char *next = strstr(p, "\"id\"");
	const char *b = strstr(p, "\"badges\"");
	if (!b || (next && b > next))
		return 0;
	const char *end = strchr(b, ']');
	if (!end)
		return 0;
	char *s = tc_strndup(b, (size_t)(end - b));
	uint32_t f = 0;
	if (strstr(s, "\"owner\"") || strstr(s, "\"broadcaster\""))
		f |= TC_F_OWNER;
	if (strstr(s, "\"moderator\""))
		f |= TC_F_MOD;
	if (strstr(s, "\"vip\""))
		f |= TC_F_VIP;
	if (strstr(s, "\"sub\"") || strstr(s, "\"subscriber\"") || strstr(s, "\"member\""))
		f |= TC_F_SUB;
	bfree(s);
	return f;
}

static void sv_profile(tc_msg_t *m, obs_data_t *prof)
{
	if (!prof)
		return;
	const char *dn = obs_data_get_string(prof, "display_name");
	const char *un = obs_data_get_string(prof, "username");
	const char *col = obs_data_get_string(prof, "color");
	m->user = bstrdup(dn && *dn ? dn : un ? un : "");
	m->user_id = bstrdup(un ? un : "");
	if (col && *col == '#')
		m->color = bstrdup(col);
	if (obs_data_get_bool(prof, "is_verified") || obs_data_get_bool(prof, "is_partner"))
		m->flags |= TC_F_VERIFIED;
}

/* Lee el chat. Devuelve el estado: 1 en directo, 0 sin directo, -1 error. */
static int sv_poll_chat(tc_conn_t *c, const char *user, char *since, size_t since_n, bool first, struct sv_seen *seen,
			struct sv_resp *out)
{
	char path[192];
	snprintf(path, sizeof(path), "/channels/%s/chat", user);
	struct sv_resp r = sv_get(c, path, first ? NULL : since);
	*out = r;
	if (r.status != 200 || !r.d)
		return -1;
	bool live = obs_data_get_bool(r.d, "live");
	obs_data_array_t *arr = obs_data_get_array(r.d, "messages");
	obs_data_t *emotes = obs_data_get_obj(r.d, "emotes");
	size_t n = arr ? obs_data_array_count(arr) : 0;
	size_t from = first && n > SV_INITIAL_MSGS ? n - SV_INITIAL_MSGS : 0;
	for (size_t i = 0; i < n; i++) {
		obs_data_t *it = obs_data_array_item(arr, i);
		const char *id = obs_data_get_string(it, "id");
		const char *at = obs_data_get_string(it, "created_at");
		if (at && *at && strcmp(at, since) > 0)
			snprintf(since, since_n, "%s", at);
		if (!id || !*id || seen_has(seen, id) || i < from) {
			if (id && *id)
				seen_add(seen, id);
			obs_data_release(it);
			continue;
		}
		seen_add(seen, id);
		tc_msg_t m = {0};
		m.kind = TC_EV_CHAT;
		m.id = bstrdup(id);
		m.text = bstrdup(obs_data_get_string(it, "body"));
		obs_data_t *prof = obs_data_get_obj(it, "profiles");
		sv_profile(&m, prof);
		obs_data_release(prof);
		m.flags |= sv_badges_raw(r.raw, id);
		sv_emotes(&m, emotes);
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
		obs_data_release(it);
	}
	obs_data_release(emotes);
	obs_data_array_release(arr);
	return live ? 1 : 0;
}

static void sv_alert(tc_conn_t *c, struct sv_seen *seen, obs_data_t *it, const char *type, bool test)
{
	const char *at = obs_data_get_string(it, "created_at");
	const char *rid = obs_data_get_string(it, "id");
	obs_data_t *prof = obs_data_get_obj(it, "profiles");
	const char *who = prof ? obs_data_get_string(prof, "username") : "";
	char id[256];
	if (rid && *rid)
		snprintf(id, sizeof(id), "sv-%s", rid);
	else
		snprintf(id, sizeof(id), "sv-%s-%s-%s", type, at ? at : "", who ? who : "");
	if (seen_has(seen, id)) {
		obs_data_release(prof);
		return;
	}
	seen_add(seen, id);

	tc_msg_t m = {0};
	m.kind = TC_EV_NOTICE;
	m.id = bstrdup(id);
	if (test)
		m.flags |= TC_F_TEST;
	sv_profile(&m, prof);
	if (!m.user || !*m.user) {
		bfree(m.user);
		obs_data_t *from = obs_data_get_obj(it, "from");
		const char *fn = from ? obs_data_get_string(from, "display_name") : "";
		const char *fu = from ? obs_data_get_string(from, "username") : "";
		m.user = bstrdup(fn && *fn ? fn : fu && *fu ? fu : test ? "Starvios" : "?");
		obs_data_release(from);
	}
	struct dstr txt = {0};
	dstr_init(&txt);
	if (!strcmp(type, "follow")) {
		dstr_copy(&txt, "ahora te sigue");
	} else if (!strcmp(type, "sub")) {
		long long months = obs_data_get_int(it, "months");
		m.flags |= TC_F_SUB;
		m.sub_months = (int)months;
		if (months > 1)
			dstr_printf(&txt, "se ha suscrito (%lld meses)", months);
		else
			dstr_copy(&txt, "se ha suscrito");
	} else if (!strcmp(type, "gift")) {
		dstr_copy(&txt, "ha regalado una suscripcion");
	} else if (!strcmp(type, "donation") || !strcmp(type, "starvies")) {
		long long st = obs_data_get_int(it, "starvies");
		const char *msg = obs_data_get_string(it, "message");
		m.kind = TC_EV_PAID;
		m.amount = (double)st;
		struct dstr a = {0};
		dstr_printf(&a, "%lld Starvies", st);
		m.amount_text = a.array;
		dstr_copy(&txt, msg && *msg ? msg : "");
	} else if (!strcmp(type, "raid")) {
		long long v = obs_data_get_int(it, "viewers");
		dstr_printf(&txt, "llega en raid con %lld espectadores", v);
	} else {
		dstr_printf(&txt, "%s", type);
	}
	m.text = txt.array;
	tc_conn_emit(c, &m);
	tc_msg_free(&m);
	obs_data_release(prof);
}

static void sv_alert_list(tc_conn_t *c, struct sv_seen *seen, obs_data_t *d, const char *key, const char *type,
			  char *since, size_t since_n, bool emit)
{
	obs_data_array_t *arr = obs_data_get_array(d, key);
	size_t n = arr ? obs_data_array_count(arr) : 0;
	for (size_t i = 0; i < n; i++) {
		obs_data_t *it = obs_data_array_item(arr, i);
		const char *at = obs_data_get_string(it, "created_at");
		if (at && *at && strcmp(at, since) > 0)
			snprintf(since, since_n, "%s", at);
		bool test = !strcmp(key, "test");
		const char *t = test ? obs_data_get_string(it, "type") : type;
		if (emit)
			sv_alert(c, seen, it, t && *t ? t : "follow", test);
		obs_data_release(it);
	}
	obs_data_array_release(arr);
}

/* Alertas: en la primera lectura solo se apunta la fecha (no repetir las de antes) */
static long sv_poll_alerts(tc_conn_t *c, const char *user, char *since, size_t since_n, bool first,
			   struct sv_seen *seen, int *retry_s)
{
	char path[192];
	snprintf(path, sizeof(path), "/channels/%s/alerts", user);
	struct sv_resp r = sv_get(c, path, since);
	*retry_s = r.retry_s;
	if (r.status == 200 && r.d) {
		char s2[64];
		snprintf(s2, sizeof(s2), "%s", since);
		sv_alert_list(c, seen, r.d, "follows", "follow", s2, sizeof(s2), !first);
		sv_alert_list(c, seen, r.d, "subs", "sub", s2, sizeof(s2), !first);
		sv_alert_list(c, seen, r.d, "donations", "donation", s2, sizeof(s2), !first);
		sv_alert_list(c, seen, r.d, "raids", "raid", s2, sizeof(s2), !first);
		/* las de prueba del panel salen siempre (para probar la escena) */
		sv_alert_list(c, seen, r.d, "test", NULL, s2, sizeof(s2), true);
		snprintf(since, since_n, "%s", s2);
	}
	long st = r.status;
	obs_data_release(r.d);
	bfree(r.raw);
	return st;
}

void tc_run_starvios(tc_conn_t *c)
{
	char user[128];
	sv_username(c->channel, user, sizeof(user));
	if (!user[0]) {
		tc_conn_status(c, TC_ST_ERROR, "Pon tu usuario de Starvios");
		return;
	}
	if (!c->key || strncmp(c->key, "stv_", 4) != 0) {
		tc_conn_status(c, TC_ST_ERROR,
			       "Falta la clave de Starvios (stv_...): creala en starvios.com/apps/developers");
		return;
	}
	struct sv_seen seen_chat = {0}, seen_alerts = {0};
	char chat_since[64], alert_since[64];
	iso_now(chat_since, sizeof(chat_since));
	iso_now(alert_since, sizeof(alert_since));
	bool first = true, alerts_first = true, alerts_ok = true;
	int last_state = -2;
	uint64_t next_alerts = 0;
	tc_conn_status(c, TC_ST_CONNECTING, "Conectando con Starvios");
	while (!tc_conn_stopping(c)) {
		struct sv_resp r;
		int st = sv_poll_chat(c, user, chat_since, sizeof(chat_since), first, &seen_chat, &r);
		int wait = SV_CHAT_MS;
		if (st < 0) {
			char err[256];
			sv_error_text(&r, err, sizeof(err));
			bool fatal = r.status == 401 || r.status == 403 || r.status == 404;
			if (r.status == 429) {
				wait = (r.retry_s > 0 ? r.retry_s : 10) * 1000;
			} else {
				if (last_state != -1 || fatal)
					tc_conn_status(c, TC_ST_ERROR, err);
				last_state = -1;
				wait = fatal ? 60000 : 15000;
			}
			obs_data_release(r.d);
			bfree(r.raw);
			if (!tc_conn_sleep(c, wait))
				break;
			continue;
		}
		obs_data_release(r.d);
		bfree(r.raw);
		first = false;
		if (st != last_state) {
			if (st == 1)
				tc_conn_status(c, TC_ST_CONNECTED, "Conectado (API oficial de Starvios)");
			else
				tc_conn_status(c, TC_ST_WAITING_LIVE, "Esperando a que empiece el directo");
			last_state = st;
		}
		/* alertas tambien sin directo (follows); el permiso puede faltar */
		if (alerts_ok && os_gettime_ns() >= next_alerts) {
			int retry = 0;
			long ast = sv_poll_alerts(c, user, alert_since, sizeof(alert_since), alerts_first, &seen_alerts,
						  &retry);
			uint64_t gap = (uint64_t)(st == 1 ? SV_ALERTS_MS : SV_OFFLINE_MS) * 1000000ULL;
			if (ast == 200) {
				alerts_first = false;
			} else if (ast == 403) {
				alerts_ok = false; /* la app no tiene el permiso de alertas: solo chat */
				blog(LOG_INFO, "[TotalChatron] Starvios/%s: sin permiso de alertas, solo chat", user);
			} else if (ast == 429) {
				gap = (uint64_t)(retry > 0 ? retry : 10) * 1000000000ULL;
			}
			next_alerts = os_gettime_ns() + gap;
		}
		if (!tc_conn_sleep(c, st == 1 ? SV_CHAT_MS : SV_OFFLINE_MS))
			break;
	}
	seen_free(&seen_chat);
	seen_free(&seen_alerts);
}
