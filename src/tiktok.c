/* TotalChatron by DarthPoti - chat de TikTok LIVE (firma gratis de Euler Stream)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * TikTok no tiene API de chat. Su web abre un WebSocket firmado; la firma
 * la da gratis Euler Stream (servicio externo, limite por conexion a
 * internet). Solo se le envia el id de la sala. Codigo propio: protobuf y
 * WebSocket nuestros. No es oficial: el usuario lo ve avisado. */
#include "conn-internal.h"
#include "http.h"
#include "version.h"
#include "pb.h"
#include <obs-data.h>
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <zlib.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

#define EULER_CONNECT "https://tiktok.eulerstream.com/webcast/rooms/%s/connect?client=ttlive-node"
#define TT_BROWSER_HEADERS "User-Agent: " TC_BROWSER_UA "\r\nAccept-Language: es-ES,es;q=0.9"

/* Parametros que manda la web de TikTok al abrir el WebSocket */
static const char *tt_ws_params =
	"version_code=180800&aid=1988&app_language=es-ES&app_name=tiktok_web&browser_platform=Win32"
	"&browser_language=es-ES&browser_name=Mozilla&browser_online=true&cookie_enabled=true"
	"&tz_name=Europe%2FMadrid&device_platform=web&identity=audience&live_id=12&webcast_language=es-ES"
	"&ws_direct=0&sup_ws_ds_opt=1&update_version_code=2.0.0&did_rule=3&screen_height=1080"
	"&screen_width=1920&heartbeat_duration=0&resp_content_type=protobuf&history_comment_count=6"
	"&client_enter=1&last_rtt=150&compress=gzip";

static char *gunzip(const uint8_t *data, size_t len, size_t *out_len)
{
	z_stream z = {0};
	if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK)
		return NULL;
	size_t cap = len * 4 + 1024, n = 0;
	char *out = bmalloc(cap);
	z.next_in = (Bytef *)data;
	z.avail_in = (uInt)len;
	int r;
	do {
		if (cap - n < 4096) {
			cap *= 2;
			if (cap > 8 * 1024 * 1024)
				break;
			out = brealloc(out, cap);
		}
		z.next_out = (Bytef *)out + n;
		z.avail_out = (uInt)(cap - n);
		r = inflate(&z, Z_NO_FLUSH);
		n = cap - z.avail_out;
	} while (r == Z_OK);
	inflateEnd(&z);
	if (r != Z_STREAM_END) {
		bfree(out);
		return NULL;
	}
	*out_len = n;
	return out;
}

/* --- Mensajes de TikTok ------------------------------------------------ */

static void tt_user(tc_msg_t *m, const uint8_t *d, size_t len)
{
	pb_reader_t r = pb_reader(d, len);
	pb_field_t f;
	while (pb_next(&r, &f)) {
		if (f.field == 1 && f.type == 0) {
			char id[32];
			snprintf(id, sizeof(id), "%llu", (unsigned long long)f.num);
			bfree(m->user_id);
			m->user_id = bstrdup(id);
		} else if (f.field == 3 && f.type == 2) {
			bfree(m->user);
			m->user = tc_strndup((const char *)f.data, f.len);
		} else if (f.field == 38 && f.type == 2 && (!m->user || !*m->user)) {
			bfree(m->user);
			m->user = tc_strndup((const char *)f.data, f.len);
		}
	}
}

static void tt_common_id(tc_msg_t *m, const uint8_t *d, size_t len)
{
	pb_reader_t r = pb_reader(d, len);
	pb_field_t f;
	while (pb_next(&r, &f))
		if (f.field == 2 && f.type == 0) {
			char id[32];
			snprintf(id, sizeof(id), "%llu", (unsigned long long)f.num);
			m->id = bstrdup(id);
		}
}

static void tt_identity(tc_msg_t *m, const uint8_t *d, size_t len)
{
	pb_reader_t r = pb_reader(d, len);
	pb_field_t f;
	while (pb_next(&r, &f)) {
		if (f.type != 0 || !f.num)
			continue;
		if (f.field == 2)
			m->flags |= TC_F_SUB;
		else if (f.field == 5)
			m->flags |= TC_F_MOD;
		else if (f.field == 6)
			m->flags |= TC_F_OWNER;
	}
}

static void tt_chat(tc_conn_t *c, const uint8_t *d, size_t len)
{
	tc_msg_t m = {0};
	m.kind = TC_EV_CHAT;
	pb_reader_t r = pb_reader(d, len);
	pb_field_t f;
	while (pb_next(&r, &f)) {
		if (f.type != 2)
			continue;
		if (f.field == 1)
			tt_common_id(&m, f.data, f.len);
		else if (f.field == 2)
			tt_user(&m, f.data, f.len);
		else if (f.field == 3)
			m.text = tc_strndup((const char *)f.data, f.len);
		else if (f.field == 18)
			tt_identity(&m, f.data, f.len);
	}
	if (m.text)
		tc_conn_emit(c, &m);
	tc_msg_free(&m);
}

static void tt_gift(tc_conn_t *c, const uint8_t *d, size_t len)
{
	tc_msg_t m = {0};
	m.kind = TC_EV_PAID;
	uint64_t repeat = 1, repeat_end = 0, gift_type = 0, diamonds = 0;
	char *name = NULL;
	pb_reader_t r = pb_reader(d, len);
	pb_field_t f;
	while (pb_next(&r, &f)) {
		if (f.field == 1 && f.type == 2)
			tt_common_id(&m, f.data, f.len);
		else if (f.field == 7 && f.type == 2)
			tt_user(&m, f.data, f.len);
		else if (f.field == 5 && f.type == 0)
			repeat = f.num;
		else if (f.field == 9 && f.type == 0)
			repeat_end = f.num;
		else if (f.field == 15 && f.type == 2) {
			pb_reader_t g = pb_reader(f.data, f.len);
			pb_field_t gf;
			while (pb_next(&g, &gf)) {
				if (gf.field == 16 && gf.type == 2 && !name)
					name = tc_strndup((const char *)gf.data, gf.len);
				else if (gf.field == 12 && gf.type == 0)
					diamonds = gf.num;
				else if (gf.field == 11 && gf.type == 0)
					gift_type = gf.num;
			}
		}
	}
	/* Los regalos en racha llegan muchas veces: solo cuenta el final */
	if (gift_type == 1 && !repeat_end) {
		bfree(name);
		tc_msg_free(&m);
		return;
	}
	struct dstr a = {0};
	dstr_printf(&a, "%s x%llu", name ? name : "Regalo", (unsigned long long)(repeat ? repeat : 1));
	m.amount_text = a.array;
	m.amount = (double)(diamonds * (repeat ? repeat : 1));
	m.text = bstrdup("");
	bfree(name);
	tc_conn_emit(c, &m);
	tc_msg_free(&m);
}

static void tt_social(tc_conn_t *c, const uint8_t *d, size_t len)
{
	/* Seguir y compartir: aviso corto */
	tc_msg_t m = {0};
	m.kind = TC_EV_NOTICE;
	uint64_t action = 0;
	pb_reader_t r = pb_reader(d, len);
	pb_field_t f;
	while (pb_next(&r, &f)) {
		if (f.field == 1 && f.type == 2)
			tt_common_id(&m, f.data, f.len);
		else if (f.field == 2 && f.type == 2)
			tt_user(&m, f.data, f.len);
		else if (f.field == 4 && f.type == 0)
			action = f.num;
	}
	m.status_text = bstrdup(action == 1 ? "follow" : action == 3 ? "share" : "social");
	tc_conn_emit(c, &m);
	tc_msg_free(&m);
}

/* WebcastRoomUserSeqMessage: espectadores ahora en el campo 3 (TikTok lo
 * manda cada pocos segundos) */
static void tt_viewers(tc_conn_t *c, const uint8_t *d, size_t len)
{
	pb_reader_t r = pb_reader(d, len);
	pb_field_t f;
	while (pb_next(&r, &f))
		if (f.field == 3 && f.type == 0) {
			tc_conn_viewers(c, (long long)f.num);
			return;
		}
}

/* WebcastResponse: mensajes(1), cursor(2), internalExt(5), routeParams(7),
 * needAck(9), pushServer(10) */
typedef struct {
	char *cursor, *ext, *push;
	struct dstr route; /* &clave=valor... ya codificado */
	bool need_ack;
} tt_resp_t;

static void tt_resp_free(tt_resp_t *t)
{
	bfree(t->cursor);
	bfree(t->ext);
	bfree(t->push);
	dstr_free(&t->route);
	memset(t, 0, sizeof(*t));
}

static void tt_process(tc_conn_t *c, const uint8_t *d, size_t len, tt_resp_t *out, long *n_msgs)
{
	pb_reader_t r = pb_reader(d, len);
	pb_field_t f;
	while (pb_next(&r, &f)) {
		if (f.field == 1 && f.type == 2) {
			pb_reader_t mr = pb_reader(f.data, f.len);
			pb_field_t mf;
			const uint8_t *payload = NULL;
			size_t plen = 0;
			char method[64] = "";
			while (pb_next(&mr, &mf)) {
				if (mf.field == 1 && mf.type == 2 && mf.len < sizeof(method)) {
					memcpy(method, mf.data, mf.len);
					method[mf.len] = 0;
				} else if (mf.field == 2 && mf.type == 2) {
					payload = mf.data;
					plen = mf.len;
				}
			}
			if (n_msgs)
				(*n_msgs)++;
			if (!payload)
				continue;
			if (!strcmp(method, "WebcastChatMessage"))
				tt_chat(c, payload, plen);
			else if (!strcmp(method, "WebcastGiftMessage"))
				tt_gift(c, payload, plen);
			else if (!strcmp(method, "WebcastSocialMessage"))
				tt_social(c, payload, plen);
			else if (!strcmp(method, "WebcastRoomUserSeqMessage"))
				tt_viewers(c, payload, plen);
		} else if (!out) {
			continue;
		} else if (f.field == 2 && f.type == 2) {
			bfree(out->cursor);
			out->cursor = tc_strndup((const char *)f.data, f.len);
		} else if (f.field == 5 && f.type == 2) {
			bfree(out->ext);
			out->ext = tc_strndup((const char *)f.data, f.len);
		} else if (f.field == 7 && f.type == 2) {
			pb_reader_t kr = pb_reader(f.data, f.len);
			pb_field_t kf;
			char *k = NULL, *v = NULL;
			while (pb_next(&kr, &kf)) {
				if (kf.field == 1 && kf.type == 2)
					k = tc_strndup((const char *)kf.data, kf.len);
				else if (kf.field == 2 && kf.type == 2)
					v = tc_strndup((const char *)kf.data, kf.len);
			}
			if (k && v && *v) {
				char *ek = tc_url_encode(k), *ev = tc_url_encode(v);
				dstr_catf(&out->route, "&%s=%s", ek, ev);
				bfree(ek);
				bfree(ev);
			}
			bfree(k);
			bfree(v);
		} else if (f.field == 9 && f.type == 0) {
			out->need_ack = f.num != 0;
		} else if (f.field == 10 && f.type == 2) {
			bfree(out->push);
			out->push = tc_strndup((const char *)f.data, f.len);
		}
	}
}

/* --- Conexion ---------------------------------------------------------- */

static void tt_unique_id(const char *in, char *out, size_t n)
{
	const char *at = strchr(in, '@');
	const char *s = at ? at + 1 : in;
	size_t i = 0;
	while (*s && *s != '/' && *s != '?' && *s != ' ' && i < n - 1)
		out[i++] = *s++;
	out[i] = 0;
}

/* 1 = en directo (room relleno), 0 = no esta en directo, -1 = error */
static int tt_room(const char *uid, char *room, size_t n, char *err, size_t errlen)
{
	struct dstr url = {0};
	char *e = tc_url_encode(uid);
	dstr_printf(&url,
		    "https://www.tiktok.com/api-live/user/room/?aid=1988&app_name=tiktok_web&device_platform=web_pc&uniqueId=%s&sourceType=54",
		    e);
	bfree(e);
	long status = 0;
	char *body = tc_http("GET", url.array, TT_BROWSER_HEADERS, NULL, &status);
	dstr_free(&url);
	int res = -1;
	obs_data_t *d = body && status == 200 ? obs_data_create_from_json(body) : NULL;
	if (!d) {
		snprintf(err, errlen, "TikTok no respondio (HTTP %ld)", status);
	} else if (obs_data_get_int(d, "statusCode") != 0) {
		snprintf(err, errlen, "La cuenta de TikTok no existe o es privada");
	} else {
		obs_data_t *data = obs_data_get_obj(d, "data");
		obs_data_t *user = data ? obs_data_get_obj(data, "user") : NULL;
		obs_data_t *lr = data ? obs_data_get_obj(data, "liveRoom") : NULL;
		const char *rid = user ? obs_data_get_string(user, "roomId") : "";
		snprintf(room, n, "%s", rid);
		res = lr && obs_data_get_int(lr, "status") == 2 && *rid ? 1 : 0;
		obs_data_release(lr);
		obs_data_release(user);
		obs_data_release(data);
	}
	obs_data_release(d);
	bfree(body);
	return res;
}

static void send_frame(tc_ws_t *ws, uint64_t log_id, const char *type, const void *payload, size_t plen)
{
	struct dstr f = {0};
	if (log_id)
		pbw_uint(&f, 2, log_id);
	pbw_str(&f, 6, "pb");
	pbw_str(&f, 7, type);
	pbw_bytes(&f, 8, payload, plen);
	tc_ws_send_binary(ws, f.array, f.len);
	dstr_free(&f);
}

static void send_enter(tc_ws_t *ws, uint64_t room)
{
	struct dstr p = {0};
	pbw_uint(&p, 1, room);
	pbw_uint(&p, 4, 12);
	pbw_str(&p, 5, "audience");
	pbw_uint(&p, 8, os_gettime_ns() & 0x3fffffffffffffffULL);
	pbw_str(&p, 9, "0");
	send_frame(ws, 0, "im_enter_room", p.array, p.len);
	dstr_free(&p);
}

static void send_heartbeat(tc_ws_t *ws, uint64_t room, uint64_t seq)
{
	struct dstr p = {0};
	pbw_uint(&p, 1, room);
	pbw_uint(&p, 2, seq);
	send_frame(ws, 0, "hb", p.array, p.len);
	dstr_free(&p);
}

/* Procesa un marco del WebSocket (WebcastPushFrame) */
static void tt_frame(tc_conn_t *c, tc_ws_t *ws, const uint8_t *d, size_t len, long *n_msgs)
{
	pb_reader_t r = pb_reader(d, len);
	pb_field_t f;
	uint64_t log_id = 0;
	bool gz = false, is_msg = false;
	const uint8_t *payload = NULL;
	size_t plen = 0;
	while (pb_next(&r, &f)) {
		if (f.field == 2 && f.type == 0)
			log_id = f.num;
		else if (f.field == 5 && f.type == 2) {
			pb_reader_t h = pb_reader(f.data, f.len);
			pb_field_t hf, key = {0};
			while (pb_next(&h, &hf)) {
				if (hf.field == 1)
					key = hf;
				else if (hf.field == 2 && pb_streq(&key, "compress_type") && pb_streq(&hf, "gzip"))
					gz = true;
			}
		} else if (f.field == 7 && f.type == 2)
			is_msg = pb_streq(&f, "msg");
		else if (f.field == 8 && f.type == 2) {
			payload = f.data;
			plen = f.len;
		}
	}
	if (!is_msg || !payload)
		return;
	char *unz = NULL;
	if (gz || (plen > 2 && payload[0] == 0x1f && payload[1] == 0x8b)) {
		size_t ul = 0;
		unz = gunzip(payload, plen, &ul);
		if (!unz)
			return;
		payload = (const uint8_t *)unz;
		plen = ul;
	}
	tt_resp_t resp = {0};
	tt_process(c, payload, plen, &resp, n_msgs);
	if (resp.need_ack && log_id && resp.ext)
		send_frame(ws, log_id, "ack", resp.ext, strlen(resp.ext));
	tt_resp_free(&resp);
	bfree(unz);
}

void tc_run_tiktok(tc_conn_t *c)
{
	char uid[128], room[64] = "", err[256] = "";
	tt_unique_id(c->channel, uid, sizeof(uid));
	while (!tc_conn_stopping(c)) {
		tc_conn_status(c, TC_ST_CONNECTING, "Buscando el directo");
		int live = tt_room(uid, room, sizeof(room), err, sizeof(err));
		if (live <= 0) {
			tc_conn_status(c, live < 0 ? TC_ST_ERROR : TC_ST_WAITING_LIVE,
				       live < 0 ? err : "Esperando a que empiece el directo");
			if (!tc_conn_sleep(c, 60000))
				break;
			continue;
		}
		/* Firma de Euler Stream */
		struct dstr url = {0};
		dstr_printf(&url, EULER_CONNECT, room);
		long status = 0;
		size_t blen = 0;
		char *cookie = NULL;
		char *body = tc_http_ex("GET", url.array, "Accept: application/protobuf", NULL, &status, &blen,
					"x-set-tt-cookie", &cookie);
		dstr_free(&url);
		if (!body || status != 200) {
			bfree(body);
			bfree(cookie);
			if (status == 429) {
				tc_conn_status(c, TC_ST_ERROR,
					       "El servicio gratis de firma (Euler Stream) llego a su limite; se reintenta en 10 minutos");
				if (!tc_conn_sleep(c, 600000))
					break;
			} else {
				snprintf(err, sizeof(err), "No se pudo firmar la conexion con TikTok (HTTP %ld)", status);
				tc_conn_status(c, TC_ST_ERROR, err);
				if (!tc_conn_sleep(c, 60000))
					break;
			}
			continue;
		}
		tt_resp_t init = {0};
		dstr_init(&init.route);
		tt_process(c, (const uint8_t *)body, blen, &init, NULL);
		bfree(body);
		if (!init.push || !init.cursor || !init.ext) {
			tt_resp_free(&init);
			bfree(cookie);
			tc_conn_status(c, TC_ST_ERROR, "Respuesta de firma incompleta");
			if (!tc_conn_sleep(c, 60000))
				break;
			continue;
		}
		char *ecur = tc_url_encode(init.cursor), *eext = tc_url_encode(init.ext);
		struct dstr ws_url = {0}, hdr = {0};
		dstr_printf(&ws_url, "%s?%s&room_id=%s&internal_ext=%s&cursor=%s%s&version_code=270000", init.push,
			    tt_ws_params, room, eext, ecur, init.route.array ? init.route.array : "");
		bfree(ecur);
		bfree(eext);
		tt_resp_free(&init);
		/* la cookie llega como "ttwid=...; Path=..." */
		if (cookie) {
			char *semi = strchr(cookie, ';');
			if (semi)
				*semi = 0;
			dstr_printf(&hdr, "Cookie: %s\r\n", cookie);
		}
		dstr_cat(&hdr, "User-Agent: " TC_BROWSER_UA "\r\n");
		bfree(cookie);
		tc_ws_t *ws = tc_ws_connect_ex(ws_url.array, hdr.array, err, sizeof(err));
		dstr_free(&ws_url);
		dstr_free(&hdr);
		if (!ws) {
			tc_conn_status(c, TC_ST_ERROR, err);
			if (!tc_conn_sleep(c, 30000))
				break;
			continue;
		}
		tc_conn_set_ws(c, ws);
		uint64_t room_n = strtoull(room, NULL, 10), seq = 1;
		send_enter(ws, room_n);
		tc_conn_status(c, TC_ST_CONNECTED, "Conectado");
		uint64_t last_hb = os_gettime_ns(), last_rx = last_hb;
		long n_msgs = 0;
		while (!tc_conn_stopping(c)) {
			char *msg = NULL;
			size_t len = 0;
			int r = tc_ws_recv(ws, &msg, &len, 1000);
			if (r < 0)
				break;
			uint64_t now = os_gettime_ns();
			if (now - last_hb >= 10000000000ULL) {
				send_heartbeat(ws, room_n, seq++);
				last_hb = now;
			}
			if (r == 0) {
				if (now - last_rx > 90000000000ULL)
					break; /* sin datos en 90 s */
				continue;
			}
			last_rx = now;
			tt_frame(c, ws, (const uint8_t *)msg, len, &n_msgs);
			bfree(msg);
		}
		tc_conn_set_ws(c, NULL);
		tc_ws_close(ws);
		if (!tc_conn_stopping(c)) {
			tc_conn_status(c, TC_ST_CONNECTING, "Reconectando");
			if (!tc_conn_sleep(c, 5000))
				break;
		}
	}
	tc_conn_status(c, TC_ST_STOPPED, "Parado");
}
