/* TotalChatron by DarthPoti - chat de Kick (WebSocket publico de su web, solo lectura)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Kick no tiene WebSocket oficial para leer el chat sin servidor propio:
 * se usa la misma conexion de invitado (Centrifugo) que abre kick.com en el
 * navegador, solo lectura y sin cuenta. No es oficial y puede cambiar: el
 * usuario lo ve avisado en la interfaz. */
#include "conn-internal.h"
#include "emotes3p.h"
#include "http.h"
#include "version.h"
#include <obs-data.h>
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

#define KICK_API "https://web.kick.com/api/v1/realtime"
#define KICK_WS_DEFAULT "wss://realtime.us-east-1.platform.kick.com/connection/websocket"
#define KICK_HEADERS "Content-Type: application/json\r\nAccept: application/json\r\nUser-Agent: " TC_BROWSER_UA

/* "micanal#123456" permite dar el id del chat a mano si la consulta falla */
static long long kick_chatroom_id(tc_conn_t *c, char *slug, size_t slen, char *err, size_t errlen)
{
	const char *hash = strchr(c->channel, '#');
	size_t n = 0;
	for (const char *p = c->channel; *p && p != hash && n < slen - 1; p++)
		if (*p != '@' && *p != ' ')
			slug[n++] = (char)tolower((unsigned char)*p);
	slug[n] = 0;
	if (hash)
		return atoll(hash + 1);
	struct dstr url = {0};
	dstr_printf(&url, "https://kick.com/api/v2/channels/%s", slug);
	long status = 0;
	char *body = tc_http("GET", url.array, "Accept: application/json\r\nUser-Agent: " TC_BROWSER_UA, NULL, &status);
	dstr_free(&url);
	long long id = 0;
	if (status == 404) {
		snprintf(err, errlen, "El canal de Kick no existe");
	} else if (status != 200 || !body) {
		snprintf(err, errlen, "Kick no respondio (HTTP %ld). Puedes poner el canal como canal#ID", status);
	} else {
		obs_data_t *d = obs_data_create_from_json(body);
		obs_data_t *room = d ? obs_data_get_obj(d, "chatroom") : NULL;
		if (room)
			id = obs_data_get_int(room, "id");
		long long uid = d ? obs_data_get_int(d, "user_id") : 0;
		if (uid > 0) { /* emotes de 7TV del canal */
			char s_uid[32];
			snprintf(s_uid, sizeof(s_uid), "%lld", uid);
			tc_emotes3p_channel(TC_KICK, c->channel, s_uid);
		}
		obs_data_release(room);
		obs_data_release(d);
		if (!id)
			snprintf(err, errlen, "Respuesta de Kick sin id de chat");
	}
	bfree(body);
	return id;
}

/* [emote:37226:KEKW] -> emote con imagen; el texto se queda con el nombre */
static void parse_kick_text(tc_msg_t *m, const char *content)
{
	struct dstr out = {0};
	dstr_init(&out);
	const char *p = content;
	while (*p) {
		if (strncmp(p, "[emote:", 7) == 0) {
			const char *idb = p + 7;
			const char *c1 = strchr(idb, ':');
			const char *close = c1 ? strchr(c1, ']') : NULL;
			if (c1 && close) {
				char id[32];
				size_t il = (size_t)(c1 - idb);
				if (il < sizeof(id)) {
					memcpy(id, idb, il);
					id[il] = 0;
					size_t start = out.len;
					dstr_ncat(&out, c1 + 1, (size_t)(close - c1 - 1));
					char url[160];
					snprintf(url, sizeof(url), "https://files.kick.com/emotes/%s/fullsize", id);
					tc_msg_add_emote(m, start, out.len - start, url);
					p = close + 1;
					continue;
				}
			}
		}
		dstr_ncat(&out, p, 1);
		p++;
	}
	m->text = out.array ? out.array : bstrdup("");
}

static void handle_chat(tc_conn_t *c, obs_data_t *d)
{
	tc_msg_t m = {0};
	m.kind = TC_EV_CHAT;
	m.id = bstrdup(obs_data_get_string(d, "id"));
	obs_data_t *sender = obs_data_get_obj(d, "sender");
	if (sender) {
		m.user = bstrdup(obs_data_get_string(sender, "username"));
		char uid[32];
		snprintf(uid, sizeof(uid), "%lld", obs_data_get_int(sender, "id"));
		m.user_id = bstrdup(uid);
		obs_data_t *ident = obs_data_get_obj(sender, "identity");
		if (ident) {
			const char *col = obs_data_get_string(ident, "color");
			if (col && *col)
				m.color = bstrdup(col);
			obs_data_array_t *badges = obs_data_get_array(ident, "badges");
			size_t nb = obs_data_array_count(badges);
			for (size_t i = 0; i < nb; i++) {
				obs_data_t *b = obs_data_array_item(badges, i);
				const char *t = obs_data_get_string(b, "type");
				if (!strcmp(t, "broadcaster"))
					m.flags |= TC_F_OWNER;
				else if (!strcmp(t, "moderator"))
					m.flags |= TC_F_MOD;
				else if (!strcmp(t, "vip") || !strcmp(t, "og"))
					m.flags |= TC_F_VIP;
				else if (!strcmp(t, "subscriber") || !strcmp(t, "founder")) {
					m.flags |= TC_F_SUB;
					m.sub_months = (int)obs_data_get_int(b, "count");
				} else if (!strcmp(t, "verified"))
					m.flags |= TC_F_VERIFIED;
				obs_data_release(b);
			}
			obs_data_array_release(badges);
			badges = obs_data_get_array(ident, "badges_v2");
			nb = obs_data_array_count(badges);
			for (size_t i = 0; i < nb; i++) {
				obs_data_t *b = obs_data_array_item(badges, i);
				const char *t = obs_data_get_string(b, "name");
				if (!strcmp(t, "broadcaster"))
					m.flags |= TC_F_OWNER;
				else if (!strcmp(t, "moderator"))
					m.flags |= TC_F_MOD;
				else if (!strcmp(t, "vip") || !strcmp(t, "og"))
					m.flags |= TC_F_VIP;
				else if (!strncmp(t, "subscriber", 10) || !strcmp(t, "founder"))
					m.flags |= TC_F_SUB;
				else if (!strcmp(t, "verified"))
					m.flags |= TC_F_VERIFIED;
				obs_data_release(b);
			}
			obs_data_array_release(badges);
			obs_data_release(ident);
		}
		obs_data_release(sender);
	}
	parse_kick_text(&m, obs_data_get_string(d, "content"));
	tc_conn_emit(c, &m);
	tc_msg_free(&m);
}

static void handle_event(tc_conn_t *c, const char *event, const char *data_json)
{
	obs_data_t *d = data_json && *data_json == '{' ? obs_data_create_from_json(data_json) : NULL;
	if (!d)
		return;
	if (strstr(event, "ChatMessageEvent")) {
		handle_chat(c, d);
	} else if (strstr(event, "MessageDeletedEvent")) {
		tc_msg_t m = {0};
		m.kind = TC_EV_DELETE_MSG;
		obs_data_t *msg = obs_data_get_obj(d, "message");
		m.target_id = bstrdup(msg ? obs_data_get_string(msg, "id") : "");
		obs_data_release(msg);
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
	} else if (strstr(event, "UserBannedEvent")) {
		tc_msg_t m = {0};
		m.kind = TC_EV_DELETE_USER;
		obs_data_t *u = obs_data_get_obj(d, "user");
		char uid[32];
		snprintf(uid, sizeof(uid), "%lld", u ? obs_data_get_int(u, "id") : 0LL);
		m.target_id = bstrdup(uid);
		obs_data_release(u);
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
	} else if (strstr(event, "ChatroomClearEvent")) {
		tc_msg_t m = {0};
		m.kind = TC_EV_CLEAR;
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
	} else if (strstr(event, "SubscriptionEvent") || strstr(event, "GiftedSubscriptionsEvent") ||
		   strstr(event, "StreamHostEvent") || strstr(event, "KicksGifted")) {
		/* En fase 0 se pasan como aviso con el nombre del evento; la 1.0 los redacta */
		tc_msg_t m = {0};
		m.kind = strstr(event, "Kicks") ? TC_EV_PAID : TC_EV_NOTICE;
		m.status_text = bstrdup(event);
		m.user = bstrdup(obs_data_get_string(d, "username"));
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
	}
	obs_data_release(d);
}

/* Pide a Kick la direccion del WebSocket y un permiso de invitado (caduca a los 45 min) */
static bool kick_guest(char **url, char **token, char *err, size_t errlen)
{
	char body[128];
	snprintf(body, sizeof(body), "{\"client_id\":\"totalchatron-%08x\"}", (unsigned)(os_gettime_ns() & 0xffffffff));
	long status = 0;
	char *resp = tc_http("POST", KICK_API "/auth/connection", KICK_HEADERS, body, &status);
	obs_data_t *d = resp && status == 200 ? obs_data_create_from_json(resp) : NULL;
	obs_data_t *data = d ? obs_data_get_obj(d, "data") : NULL;
	const char *tok = data ? obs_data_get_string(data, "token") : "";
	*token = *tok ? bstrdup(tok) : NULL;
	obs_data_release(data);
	obs_data_release(d);
	bfree(resp);
	if (!*token) {
		snprintf(err, errlen, "Kick no dio permiso de invitado (HTTP %ld)", status);
		return false;
	}
	/* Direccion del servidor (si falla, la conocida) */
	snprintf(body, sizeof(body),
		 "{\"client\":{\"id\":null,\"type\":\"web\"},\"capabilities\":{\"accepted_providers\":[{\"provider\":\"centrifugo\"}]}}");
	resp = tc_http("POST", KICK_API "/connection", KICK_HEADERS, body, &status);
	char *u = resp ? tc_extract_between(resp, "\"url\":\"", '"') : NULL;
	bfree(resp);
	*url = u && strncmp(u, "wss://", 6) == 0 ? u : (bfree(u), bstrdup(KICK_WS_DEFAULT));
	return true;
}

/* Espectadores ahora (livestream.viewer_count de la ficha publica del canal).
 * -1 si no hay directo o Kick no responde. */
static long long kick_viewers(const char *slug)
{
	struct dstr url = {0};
	dstr_printf(&url, "https://kick.com/api/v2/channels/%s", slug);
	long status = 0;
	char *body = tc_http("GET", url.array, "Accept: application/json\r\nUser-Agent: " TC_BROWSER_UA, NULL, &status);
	dstr_free(&url);
	long long n = -1;
	obs_data_t *d = body && status == 200 ? obs_data_create_from_json(body) : NULL;
	obs_data_t *live = d ? obs_data_get_obj(d, "livestream") : NULL;
	if (live && obs_data_has_user_value(live, "viewer_count"))
		n = obs_data_get_int(live, "viewer_count");
	obs_data_release(live);
	obs_data_release(d);
	bfree(body);
	return n;
}

/* Avisos ya vistos (el mismo evento llega por los dos canales): huella de
 * evento + datos, ultimos 64. Cada canal de Kick tiene su hilo: va por hilo. */
static bool kick_seen(const char *ev, const char *data)
{
	static _Thread_local uint64_t ring[64];
	static _Thread_local int pos;
	uint64_t h = 1469598103934665603ULL;
	for (const char *p = ev; *p; p++)
		h = (h ^ (uint8_t)*p) * 1099511628211ULL;
	h = (h ^ '|') * 1099511628211ULL;
	for (const char *p = data; *p; p++)
		h = (h ^ (uint8_t)*p) * 1099511628211ULL;
	for (int i = 0; i < 64; i++)
		if (ring[i] == h)
			return true;
	ring[pos] = h;
	pos = (pos + 1) % 64;
	return false;
}

static void kick_handle_frame(tc_conn_t *c, tc_ws_t *ws, long long room, const char *json, bool *connected)
{
	if (!strcmp(json, "{}")) { /* ping del servidor */
		tc_ws_send_text(ws, "{}");
		return;
	}
	obs_data_t *d = obs_data_create_from_json(json);
	if (!d)
		return;
	obs_data_t *conn = obs_data_get_obj(d, "connect");
	obs_data_t *push = obs_data_get_obj(d, "push");
	obs_data_t *error = obs_data_get_obj(d, "error");
	if (conn && !*connected) {
		*connected = true;
		struct dstr sub = {0};
		dstr_printf(&sub, "{\"id\":2,\"subscribe\":{\"channel\":\"chatrooms.%lld.v2\"}}", room);
		tc_ws_send_text(ws, sub.array);
		dstr_printf(&sub, "{\"id\":3,\"subscribe\":{\"channel\":\"chatroom_%lld\"}}", room);
		tc_ws_send_text(ws, sub.array);
		dstr_free(&sub);
	} else if (obs_data_get_int(d, "id") == 2 && obs_data_has_user_value(d, "subscribe")) {
		tc_conn_status(c, TC_ST_CONNECTED, "Conectado");
	} else if (error) {
		tc_conn_status(c, TC_ST_ERROR, obs_data_get_string(error, "message"));
	} else if (push) {
		obs_data_t *pub = obs_data_get_obj(push, "pub");
		obs_data_t *pd = pub ? obs_data_get_obj(pub, "data") : NULL;
		/* Kick manda lo mismo por los dos canales (chatrooms.N.v2 y el antiguo
		 * chatroom_N): los mensajes de chat solo se cogen del primero y el
		 * resto de avisos, una sola vez */
		const char *chan = obs_data_get_string(push, "channel");
		const char *ev = pd ? obs_data_get_string(pd, "event") : "";
		const char *evd = pd ? obs_data_get_string(pd, "data") : "";
		bool v2 = strstr(chan, ".v2") != NULL;
		if (pd && (strstr(ev, "ChatMessageEvent") ? v2 : !kick_seen(ev, evd)))
			handle_event(c, ev, evd);
		obs_data_release(pd);
		obs_data_release(pub);
	}
	obs_data_release(error);
	obs_data_release(push);
	obs_data_release(conn);
	obs_data_release(d);
}

void tc_run_kick(tc_conn_t *c)
{
	char slug[128], err[256] = "";
	int backoff = 2000;
	long long room = 0;
	while (!tc_conn_stopping(c) && !room) {
		tc_conn_status(c, TC_ST_CONNECTING, "Buscando el canal");
		room = kick_chatroom_id(c, slug, sizeof(slug), err, sizeof(err));
		if (!room) {
			tc_conn_status(c, TC_ST_ERROR, err);
			if (!tc_conn_sleep(c, 60000))
				break;
		}
	}
	while (!tc_conn_stopping(c)) {
		tc_conn_status(c, TC_ST_CONNECTING, "Conectando");
		char *url = NULL, *token = NULL;
		tc_ws_t *ws = NULL;
		if (kick_guest(&url, &token, err, sizeof(err)))
			ws = tc_ws_connect(url, err, sizeof(err));
		bfree(url);
		if (!ws) {
			bfree(token);
			tc_conn_status(c, TC_ST_ERROR, err);
			if (!tc_conn_sleep(c, backoff))
				break;
			backoff = backoff < 60000 ? backoff * 2 : 60000;
			continue;
		}
		tc_conn_set_ws(c, ws);
		struct dstr hello = {0};
		dstr_printf(&hello, "{\"id\":1,\"connect\":{\"token\":\"%s\",\"name\":\"js\"}}", token);
		tc_ws_send_text(ws, hello.array);
		dstr_free(&hello);
		bfree(token);
		bool connected = false;
		uint64_t start = os_gettime_ns(), last = start, next_viewers = 0;
		while (!tc_conn_stopping(c)) {
			char *msg = NULL;
			int r = tc_ws_recv(ws, &msg, NULL, 1000);
			if (r < 0)
				break;
			uint64_t now = os_gettime_ns();
			if (connected && now >= next_viewers && slug[0]) { /* cada minuto */
				next_viewers = now + 60000000000ULL;
				tc_conn_viewers(c, kick_viewers(slug));
			}
			/* Sin noticias en 60 s (el servidor hace ping cada 25 s) o el permiso
			 * de invitado va a caducar (45 min): conexion nueva */
			if (r == 0) {
				if (now - last > 60000000000ULL || now - start > 2400000000000ULL)
					break;
				continue;
			}
			last = now;
			backoff = 2000;
			/* Centrifugo puede juntar varios JSON separados por saltos de linea */
			char *save = NULL;
			for (char *line = strtok_r(msg, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
				kick_handle_frame(c, ws, room, line, &connected);
			bfree(msg);
			if (now - start > 2400000000000ULL)
				break;
		}
		tc_conn_set_ws(c, NULL);
		tc_ws_close(ws);
		if (!tc_conn_stopping(c)) {
			tc_conn_status(c, TC_ST_CONNECTING, "Reconectando");
			if (!tc_conn_sleep(c, backoff))
				break;
			backoff = backoff < 60000 ? backoff * 2 : 60000;
		}
	}
	tc_conn_status(c, TC_ST_STOPPED, "Parado");
}
