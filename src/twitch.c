/* TotalChatron by DarthPoti - chat de Twitch (IRC anonimo por WebSocket)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "conn-internal.h"
#include "emotes3p.h"
#include "http.h"
#include "version.h"
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

#define TWITCH_IRC "wss://irc-ws.chat.twitch.tv:443"

/* Valor de una etiqueta IRCv3 ya sin escapes (bfree). NULL si no esta. */
static char *tag_get(const char *tags, size_t tags_len, const char *key)
{
	size_t kl = strlen(key);
	const char *p = tags, *end = tags + tags_len;
	while (p < end) {
		const char *semi = memchr(p, ';', (size_t)(end - p));
		if (!semi)
			semi = end;
		if ((size_t)(semi - p) > kl && memcmp(p, key, kl) == 0 && p[kl] == '=') {
			const char *v = p + kl + 1;
			struct dstr out = {0};
			dstr_init(&out);
			for (const char *q = v; q < semi; q++) {
				if (*q == '\\' && q + 1 < semi) {
					q++;
					char c = *q == 's' ? ' ' : *q == ':' ? ';' : *q == 'r' ? '\r' : *q == 'n' ? '\n' : *q;
					dstr_ncat(&out, &c, 1);
				} else {
					dstr_ncat(&out, q, 1);
				}
			}
			if (!out.array)
				return bstrdup("");
			return out.array;
		}
		p = semi + 1;
	}
	return NULL;
}

/* Posicion en bytes del caracter numero cp (UTF-8) */
static size_t cp_to_byte(const char *s, size_t cp)
{
	size_t i = 0, n = 0;
	while (s[i] && n < cp) {
		unsigned char c = (unsigned char)s[i];
		i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
		n++;
	}
	return i;
}

/* emotes=25:0-4,12-16/1902:6-10 */
static void parse_emotes(tc_msg_t *m, const char *em)
{
	if (!em || !*em || !m->text)
		return;
	char *copy = bstrdup(em);
	char *save1 = NULL;
	for (char *grp = strtok_r(copy, "/", &save1); grp; grp = strtok_r(NULL, "/", &save1)) {
		char *colon = strchr(grp, ':');
		if (!colon)
			continue;
		*colon = 0;
		char url[256];
		snprintf(url, sizeof(url), "https://static-cdn.jtvnw.net/emoticons/v2/%s/default/dark/2.0", grp);
		char *save2 = NULL;
		for (char *r = strtok_r(colon + 1, ",", &save2); r; r = strtok_r(NULL, ",", &save2)) {
			long a = strtol(r, NULL, 10);
			const char *dash = strchr(r, '-');
			if (!dash)
				continue;
			long b = strtol(dash + 1, NULL, 10);
			size_t s = cp_to_byte(m->text, (size_t)a), e = cp_to_byte(m->text, (size_t)b + 1);
			if (e > s)
				tc_msg_add_emote(m, s, e - s, url);
		}
	}
	bfree(copy);
}

static void parse_badges(tc_msg_t *m, const char *badges, const char *badge_info)
{
	if (badges) {
		if (strstr(badges, "broadcaster/"))
			m->flags |= TC_F_OWNER;
		if (strstr(badges, "moderator/"))
			m->flags |= TC_F_MOD;
		if (strstr(badges, "vip/"))
			m->flags |= TC_F_VIP;
		if (strstr(badges, "subscriber/") || strstr(badges, "founder/"))
			m->flags |= TC_F_SUB;
	}
	if (badge_info) {
		const char *s = strstr(badge_info, "subscriber/");
		if (!s)
			s = strstr(badge_info, "founder/");
		if (s)
			m->sub_months = atoi(strchr(s, '/') + 1);
	}
}

/* Procesa una linea IRC. Devuelve false si hay que reconectar. */
static bool handle_line(tc_conn_t *c, tc_ws_t *ws, const char *line, size_t len)
{
	const char *tags = NULL;
	size_t tags_len = 0;
	const char *p = line, *end = line + len;
	if (p < end && *p == '@') {
		const char *sp = memchr(p, ' ', (size_t)(end - p));
		if (!sp)
			return true;
		tags = p + 1;
		tags_len = (size_t)(sp - tags);
		p = sp + 1;
	}
	const char *prefix = NULL;
	size_t prefix_len = 0;
	if (p < end && *p == ':') {
		const char *sp = memchr(p, ' ', (size_t)(end - p));
		if (!sp)
			return true;
		prefix = p + 1;
		prefix_len = (size_t)(sp - prefix);
		p = sp + 1;
	}
	const char *sp = memchr(p, ' ', (size_t)(end - p));
	size_t cmd_len = sp ? (size_t)(sp - p) : (size_t)(end - p);
	char cmd[32] = "";
	if (cmd_len >= sizeof(cmd))
		return true;
	memcpy(cmd, p, cmd_len);
	cmd[cmd_len] = 0;
	const char *params = sp ? sp + 1 : end;
	const char *trailing = NULL;
	for (const char *q = params; q < end; q++) {
		if (*q == ':' && (q == params || q[-1] == ' ')) {
			trailing = q + 1;
			break;
		}
	}
	char *text = trailing ? tc_strndup(trailing, (size_t)(end - trailing)) : NULL;

	if (strcmp(cmd, "PING") == 0) {
		struct dstr pong = {0};
		dstr_printf(&pong, "PONG :%s", text ? text : "tmi.twitch.tv");
		tc_ws_send_text(ws, pong.array);
		dstr_free(&pong);
	} else if (strcmp(cmd, "RECONNECT") == 0) {
		bfree(text);
		return false;
	} else if (strcmp(cmd, "PRIVMSG") == 0 || strcmp(cmd, "USERNOTICE") == 0) {
		tc_msg_t m = {0};
		bool notice = cmd[0] == 'U';
		m.kind = notice ? TC_EV_NOTICE : TC_EV_CHAT;
		m.id = tag_get(tags, tags_len, "id");
		m.user = tag_get(tags, tags_len, "display-name");
		if ((!m.user || !*m.user) && prefix) {
			bfree(m.user);
			const char *bang = memchr(prefix, '!', prefix_len);
			m.user = tc_strndup(prefix, bang ? (size_t)(bang - prefix) : prefix_len);
		}
		m.user_id = tag_get(tags, tags_len, "user-id");
		char *room = tag_get(tags, tags_len, "room-id");
		tc_emotes3p_channel(TC_TWITCH, c->channel, room);
		bfree(room);
		m.color = tag_get(tags, tags_len, "color");
		if (m.color && !*m.color) {
			bfree(m.color);
			m.color = NULL;
		}
		/* /me llega como \1ACTION texto\1 */
		if (text && strncmp(text, "\001ACTION ", 8) == 0) {
			size_t tl = strlen(text);
			char *t = tc_strndup(text + 8, tl > 9 ? tl - 9 : 0);
			bfree(text);
			text = t;
		}
		m.text = text;
		text = NULL;
		char *badges = tag_get(tags, tags_len, "badges");
		char *binfo = tag_get(tags, tags_len, "badge-info");
		parse_badges(&m, badges, binfo);
		bfree(badges);
		bfree(binfo);
		char *first = tag_get(tags, tags_len, "first-msg");
		if (first && strcmp(first, "1") == 0)
			m.flags |= TC_F_FIRST;
		bfree(first);
		char *em = tag_get(tags, tags_len, "emotes");
		parse_emotes(&m, em);
		bfree(em);
		char *bits = tag_get(tags, tags_len, "bits");
		if (bits) {
			m.kind = TC_EV_PAID;
			m.amount = atof(bits);
			struct dstr a = {0};
			dstr_printf(&a, "%s bits", bits);
			m.amount_text = a.array;
			bfree(bits);
		}
		if (notice) {
			/* Aviso escrito por Twitch; el texto del usuario (si hay) va aparte */
			char *sys = tag_get(tags, tags_len, "system-msg");
			if (sys) {
				m.status_text = sys;
			}
		}
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
	} else if (strcmp(cmd, "CLEARMSG") == 0) {
		tc_msg_t m = {0};
		m.kind = TC_EV_DELETE_MSG;
		m.target_id = tag_get(tags, tags_len, "target-msg-id");
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
	} else if (strcmp(cmd, "CLEARCHAT") == 0) {
		tc_msg_t m = {0};
		m.target_id = tag_get(tags, tags_len, "target-user-id");
		m.kind = m.target_id ? TC_EV_DELETE_USER : TC_EV_CLEAR;
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
	} else if (strcmp(cmd, "366") == 0) {
		tc_conn_status(c, TC_ST_CONNECTED, "Conectado");
	} else if (strcmp(cmd, "NOTICE") == 0 && text) {
		/* p.ej. canal inexistente o suspendido */
		tc_conn_status(c, TC_ST_ERROR, text);
	}
	bfree(text);
	return true;
}

/* Espectadores de Twitch sin iniciar sesion: api.ivr.fi (publica, la usan
 * muchos bots). -1 si no esta en directo o no responde. */
static long long twitch_viewers(const char *chan)
{
	struct dstr url = {0};
	dstr_printf(&url, "https://api.ivr.fi/v2/twitch/user?login=%s", chan);
	long status = 0;
	char *body = tc_http("GET", url.array, "Accept: application/json\r\nUser-Agent: " TC_USER_AGENT, NULL, &status);
	dstr_free(&url);
	long long v = -1;
	const char *st = status == 200 && body ? strstr(body, "\"stream\":{") : NULL;
	const char *p = st ? strstr(st, "\"viewersCount\":") : NULL;
	if (p)
		v = atoll(p + strlen("\"viewersCount\":"));
	bfree(body);
	return v;
}

void tc_run_twitch(tc_conn_t *c)
{
	char chan[128];
	size_t n = 0;
	for (const char *p = c->channel; *p && n < sizeof(chan) - 1; p++)
		if (*p != '#' && *p != '@' && *p != ' ')
			chan[n++] = (char)tolower((unsigned char)*p);
	chan[n] = 0;
	int backoff = 1000;
	while (!tc_conn_stopping(c)) {
		tc_conn_status(c, TC_ST_CONNECTING, "Conectando");
		char err[256] = "";
		tc_ws_t *ws = tc_ws_connect(TWITCH_IRC, err, sizeof(err));
		if (!ws) {
			tc_conn_status(c, TC_ST_ERROR, err);
			if (!tc_conn_sleep(c, backoff))
				break;
			backoff = backoff < 30000 ? backoff * 2 : 30000;
			continue;
		}
		tc_conn_set_ws(c, ws);
		char nick[64];
		snprintf(nick, sizeof(nick), "NICK justinfan%d", 10000 + (int)(os_gettime_ns() % 80000));
		tc_ws_send_text(ws, "CAP REQ :twitch.tv/tags twitch.tv/commands");
		tc_ws_send_text(ws, "PASS SCHMOOPIIE");
		tc_ws_send_text(ws, nick);
		struct dstr join = {0};
		dstr_printf(&join, "JOIN #%s", chan);
		tc_ws_send_text(ws, join.array);
		dstr_free(&join);
		uint64_t last = os_gettime_ns(), next_viewers = 0;
		bool ok = true;
		while (ok && !tc_conn_stopping(c)) {
			char *msg = NULL;
			size_t len = 0;
			int r = tc_ws_recv(ws, &msg, &len, 1000);
			if (r < 0)
				break;
			uint64_t now = os_gettime_ns();
			if (now >= next_viewers) { /* cada minuto */
				next_viewers = now + 60000000000ULL;
				tc_conn_viewers(c, twitch_viewers(chan));
			}
			if (r == 0) {
				/* Twitch manda PING cada ~5 min; si en 6 min nada, reconectar */
				if (now - last > 360000000000ULL)
					break;
				continue;
			}
			last = now;
			backoff = 1000;
			/* Un mensaje puede traer varias lineas */
			const char *s = msg, *e = msg + len;
			while (s < e) {
				const char *nl = memchr(s, '\n', (size_t)(e - s));
				const char *le = nl ? nl : e;
				size_t ll = (size_t)(le - s);
				if (ll && s[ll - 1] == '\r')
					ll--;
				if (ll && !handle_line(c, ws, s, ll)) {
					ok = false;
					break;
				}
				s = nl ? nl + 1 : e;
			}
			bfree(msg);
		}
		tc_conn_set_ws(c, NULL);
		tc_ws_close(ws);
		if (!tc_conn_stopping(c)) {
			tc_conn_status(c, TC_ST_CONNECTING, "Reconectando");
			if (!tc_conn_sleep(c, backoff))
				break;
			backoff = backoff < 30000 ? backoff * 2 : 30000;
		}
	}
	tc_conn_status(c, TC_ST_STOPPED, "Parado");
}
