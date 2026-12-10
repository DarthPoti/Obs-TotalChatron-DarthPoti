/* TotalChatron by DarthPoti - chat de Kick (WebSocket publico de su web, solo lectura)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Kick no tiene WebSocket oficial para leer el chat sin servidor propio:
 * se usa el mismo canal publico (Pusher) que usa kick.com en el navegador.
 * No es oficial y puede cambiar: el usuario lo ve avisado en la interfaz. */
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

#define KICK_PUSHER "wss://ws-us2.pusher.com/app/32cbd69e4b950bf97679?protocol=7&client=js&version=8.4.0&flash=false"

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
		tc_ws_t *ws = tc_ws_connect(KICK_PUSHER, err, sizeof(err));
		if (!ws) {
			tc_conn_status(c, TC_ST_ERROR, err);
			if (!tc_conn_sleep(c, backoff))
				break;
			backoff = backoff < 60000 ? backoff * 2 : 60000;
			continue;
		}
		tc_conn_set_ws(c, ws);
		uint64_t last = os_gettime_ns();
		while (!tc_conn_stopping(c)) {
			char *msg = NULL;
			int r = tc_ws_recv(ws, &msg, NULL, 1000);
			if (r < 0)
				break;
			uint64_t now = os_gettime_ns();
			if (r == 0) {
				/* Pusher pide actividad: ping propio cada 60 s, corte a los 150 s */
				if (now - last > 150000000000ULL)
					break;
				if (now - last > 60000000000ULL && (now - last) % 60000000000ULL < 1000000000ULL)
					tc_ws_send_text(ws, "{\"event\":\"pusher:ping\",\"data\":{}}");
				continue;
			}
			last = now;
			obs_data_t *env = obs_data_create_from_json(msg);
			const char *event = env ? obs_data_get_string(env, "event") : "";
			if (!strcmp(event, "pusher:connection_established")) {
				struct dstr sub = {0};
				dstr_printf(&sub,
					    "{\"event\":\"pusher:subscribe\",\"data\":{\"auth\":\"\",\"channel\":\"chatrooms.%lld.v2\"}}",
					    room);
				tc_ws_send_text(ws, sub.array);
				dstr_printf(&sub,
					    "{\"event\":\"pusher:subscribe\",\"data\":{\"auth\":\"\",\"channel\":\"chatroom_%lld\"}}",
					    room);
				tc_ws_send_text(ws, sub.array);
				dstr_free(&sub);
			} else if (!strcmp(event, "pusher_internal:subscription_succeeded")) {
				backoff = 2000;
				tc_conn_status(c, TC_ST_CONNECTED, "Conectado");
			} else if (!strcmp(event, "pusher:ping")) {
				tc_ws_send_text(ws, "{\"event\":\"pusher:pong\",\"data\":{}}");
			} else if (!strcmp(event, "pusher:error")) {
				tc_conn_status(c, TC_ST_ERROR, "Kick rechazo la conexion");
			} else if (*event && strncmp(event, "pusher", 6) != 0) {
				/* data viene como texto JSON dentro del JSON */
				handle_event(c, event, obs_data_get_string(env, "data"));
			}
			obs_data_release(env);
			bfree(msg);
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
