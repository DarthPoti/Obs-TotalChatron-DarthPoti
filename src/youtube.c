/* TotalChatron by DarthPoti - chat de YouTube (lectura publica del chat, sin clave)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Lee el chat publico del directo igual que la pagina de YouTube. No es
 * una API oficial: el usuario lo ve marcado como beta. La via oficial con
 * clave propia de Google llega en la 1.1. */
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

#define YT_HEADERS "User-Agent: " TC_BROWSER_UA "\r\nAccept-Language: es-ES,es;q=0.9,en;q=0.8\r\nCookie: SOCS=CAI"

static bool is_video_id(const char *s, size_t n)
{
	if (n != 11)
		return false;
	for (size_t i = 0; i < n; i++)
		if (!isalnum((unsigned char)s[i]) && s[i] != '-' && s[i] != '_')
			return false;
	return true;
}

/* Convierte lo que escribe el usuario en la URL a abrir */
static char *yt_page_url(const char *in)
{
	struct dstr u = {0};
	const char *v = strstr(in, "v=");
	const char *be = strstr(in, "youtu.be/");
	const char *live = strstr(in, "/live/");
	const char *at = strchr(in, '@');
	const char *uc = strstr(in, "UC");
	if (v && is_video_id(v + 2, strcspn(v + 2, "&#?/ ")))
		dstr_printf(&u, "https://www.youtube.com/watch?v=%.11s", v + 2);
	else if (be)
		dstr_printf(&u, "https://www.youtube.com/watch?v=%.11s", be + 9);
	else if (live && is_video_id(live + 6, strcspn(live + 6, "&#?/ ")))
		dstr_printf(&u, "https://www.youtube.com/watch?v=%.11s", live + 6);
	else if (at)
		dstr_printf(&u, "https://www.youtube.com/@%.*s/live", (int)strcspn(at + 1, "/?# "), at + 1);
	else if (uc && strlen(uc) >= 24)
		dstr_printf(&u, "https://www.youtube.com/channel/%.24s/live", uc);
	else if (is_video_id(in, strlen(in)))
		dstr_printf(&u, "https://www.youtube.com/watch?v=%s", in);
	else
		dstr_printf(&u, "https://www.youtube.com/@%s/live", in);
	return u.array;
}

/* Texto de "runs" (texto + emojis). Emojis con imagen se apuntan como emote. */
static void runs_to_text(tc_msg_t *m, obs_data_t *message)
{
	struct dstr t = {0};
	dstr_init(&t);
	obs_data_array_t *runs = message ? obs_data_get_array(message, "runs") : NULL;
	size_t n = obs_data_array_count(runs);
	for (size_t i = 0; i < n; i++) {
		obs_data_t *r = obs_data_array_item(runs, i);
		const char *txt = obs_data_get_string(r, "text");
		obs_data_t *emoji = obs_data_get_obj(r, "emoji");
		if (*txt) {
			dstr_cat(&t, txt);
		} else if (emoji) {
			obs_data_array_t *sc = obs_data_get_array(emoji, "shortcuts");
			obs_data_t *img = obs_data_get_obj(emoji, "image");
			obs_data_array_t *th = img ? obs_data_get_array(img, "thumbnails") : NULL;
			obs_data_t *t0 = obs_data_array_count(th) ? obs_data_array_item(th, obs_data_array_count(th) - 1) : NULL;
			const char *id = obs_data_get_string(emoji, "emojiId");
			bool custom = obs_data_get_bool(emoji, "isCustomEmoji");
			size_t start = t.len;
			if (!custom && id && *id && (unsigned char)id[0] >= 0x80) {
				dstr_cat(&t, id); /* emoji Unicode normal: se queda como texto */
			} else {
				const char *label = NULL;
				obs_data_t *acc = img ? obs_data_get_obj(img, "accessibility") : NULL;
				obs_data_t *ad = acc ? obs_data_get_obj(acc, "accessibilityData") : NULL;
				label = ad ? obs_data_get_string(ad, "label") : NULL;
				dstr_catf(&t, ":%s:", label && *label ? label : "emoji");
				obs_data_release(ad);
				obs_data_release(acc);
				if (t0)
					tc_msg_add_emote(m, start, t.len - start, obs_data_get_string(t0, "url"));
			}
			obs_data_release(t0);
			obs_data_array_release(th);
			obs_data_release(img);
			obs_data_array_release(sc);
		}
		obs_data_release(emoji);
		obs_data_release(r);
	}
	obs_data_array_release(runs);
	m->text = t.array ? t.array : bstrdup("");
}

static const char *simple_text(obs_data_t *parent, const char *key)
{
	obs_data_t *o = obs_data_get_obj(parent, key);
	const char *s = o ? obs_data_get_string(o, "simpleText") : "";
	obs_data_release(o); /* parent conserva la cadena */
	return s;
}

static void author_badges(tc_msg_t *m, obs_data_t *r)
{
	obs_data_array_t *b = obs_data_get_array(r, "authorBadges");
	size_t n = obs_data_array_count(b);
	for (size_t i = 0; i < n; i++) {
		obs_data_t *it = obs_data_array_item(b, i);
		obs_data_t *br = obs_data_get_obj(it, "liveChatAuthorBadgeRenderer");
		obs_data_t *icon = br ? obs_data_get_obj(br, "icon") : NULL;
		const char *type = icon ? obs_data_get_string(icon, "iconType") : "";
		if (!strcmp(type, "OWNER"))
			m->flags |= TC_F_OWNER;
		else if (!strcmp(type, "MODERATOR"))
			m->flags |= TC_F_MOD;
		else if (!strcmp(type, "VERIFIED"))
			m->flags |= TC_F_VERIFIED;
		else if (br && obs_data_has_user_value(br, "customThumbnail"))
			m->flags |= TC_F_SUB; /* insignia de miembro */
		obs_data_release(icon);
		obs_data_release(br);
		obs_data_release(it);
	}
	obs_data_array_release(b);
}

static void handle_item(tc_conn_t *c, obs_data_t *item)
{
	static const char *renderers[] = {"liveChatTextMessageRenderer", "liveChatPaidMessageRenderer",
					  "liveChatPaidStickerRenderer", "liveChatMembershipItemRenderer",
					  "liveChatSponsorshipsGiftPurchaseAnnouncementRenderer"};
	for (size_t k = 0; k < sizeof(renderers) / sizeof(renderers[0]); k++) {
		obs_data_t *r = obs_data_get_obj(item, renderers[k]);
		if (!r)
			continue;
		tc_msg_t m = {0};
		m.kind = k == 0 ? TC_EV_CHAT : (k <= 2 ? TC_EV_PAID : TC_EV_NOTICE);
		m.id = bstrdup(obs_data_get_string(r, "id"));
		m.user = bstrdup(simple_text(r, "authorName"));
		m.user_id = bstrdup(obs_data_get_string(r, "authorExternalChannelId"));
		author_badges(&m, r);
		obs_data_t *msg = obs_data_get_obj(r, "message");
		runs_to_text(&m, msg);
		obs_data_release(msg);
		if (k == 1 || k == 2) {
			m.amount_text = bstrdup(simple_text(r, "purchaseAmountText"));
			m.amount = atof(m.amount_text + strcspn(m.amount_text, "0123456789"));
		}
		if (k == 3) {
			obs_data_t *hs = obs_data_get_obj(r, "headerSubtext");
			if (hs) {
				tc_msg_t tmp = {0};
				runs_to_text(&tmp, hs);
				m.status_text = tmp.text;
				tmp.text = NULL;
				tc_msg_free(&tmp);
			}
			obs_data_release(hs);
		}
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
		obs_data_release(r);
		return;
	}
	/* Regalos nuevos de YouTube (Jewels) */
	obs_data_t *g = obs_data_get_obj(item, "giftMessageViewModel");
	if (g) {
		tc_msg_t m = {0};
		m.kind = TC_EV_PAID;
		m.id = bstrdup(obs_data_get_string(g, "id"));
		obs_data_t *an = obs_data_get_obj(g, "authorName");
		obs_data_t *tx = obs_data_get_obj(g, "text");
		const char *name = an ? obs_data_get_string(an, "content") : "";
		size_t nl = strlen(name);
		while (nl && name[nl - 1] == ' ')
			nl--;
		m.user = tc_strndup(name, nl);
		m.amount_text = bstrdup(tx ? obs_data_get_string(tx, "content") : "");
		m.text = bstrdup("");
		obs_data_release(an);
		obs_data_release(tx);
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
		obs_data_release(g);
	}
}

static void handle_action(tc_conn_t *c, obs_data_t *a)
{
	obs_data_t *add = obs_data_get_obj(a, "addChatItemAction");
	if (add) {
		obs_data_t *item = obs_data_get_obj(add, "item");
		if (item)
			handle_item(c, item);
		obs_data_release(item);
		obs_data_release(add);
		return;
	}
	obs_data_t *del = obs_data_get_obj(a, "markChatItemAsDeletedAction");
	if (del) {
		tc_msg_t m = {0};
		m.kind = TC_EV_DELETE_MSG;
		m.target_id = bstrdup(obs_data_get_string(del, "targetItemId"));
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
		obs_data_release(del);
		return;
	}
	obs_data_t *dau = obs_data_get_obj(a, "markChatItemsByAuthorAsDeletedAction");
	if (dau) {
		tc_msg_t m = {0};
		m.kind = TC_EV_DELETE_USER;
		m.target_id = bstrdup(obs_data_get_string(dau, "externalChannelId"));
		tc_conn_emit(c, &m);
		tc_msg_free(&m);
		obs_data_release(dau);
	}
}

/* Espectadores ahora ("originalViewCount" de updated_metadata, la misma
 * consulta que hace la web para el contador). -1 si no se sabe. */
static long long yt_viewers(const char *video, const char *ver)
{
	struct dstr body = {0};
	dstr_printf(&body, "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"%s\",\"hl\":\"es\"}},\"videoId\":\"%s\"}",
		    ver, video);
	long status = 0;
	char *resp = tc_http("POST", "https://www.youtube.com/youtubei/v1/updated_metadata?prettyPrint=false",
			     YT_HEADERS "\r\nContent-Type: application/json", body.array, &status);
	dstr_free(&body);
	long long n = -1;
	char *v = resp && status == 200 ? tc_extract_between(resp, "\"originalViewCount\":\"", '"') : NULL;
	if (v && *v >= '0' && *v <= '9')
		n = atoll(v);
	bfree(v);
	bfree(resp);
	return n;
}

/* Busca en la pagina el id del directo, la version del cliente y el
 * primer "continuation" del chat. false si no esta en directo. */
static bool yt_find_live(const char *page, char **video, char **ver, char **cont)
{
	*video = *ver = *cont = NULL;
	const char *chat = strstr(page, "\"liveChatRenderer\":{");
	if (!chat)
		return false;
	*cont = tc_extract_between(chat, "\"continuation\":\"", '"');
	*ver = tc_extract_between(page, "\"INNERTUBE_CLIENT_VERSION\":\"", '"');
	const char *cv = strstr(page, "\"currentVideoEndpoint\":");
	*video = cv ? tc_extract_between(cv, "\"videoId\":\"", '"') : NULL;
	return *cont && *ver;
}

void tc_run_youtube(tc_conn_t *c)
{
	char *page_url = yt_page_url(c->channel);
	while (!tc_conn_stopping(c)) {
		tc_conn_status(c, TC_ST_CONNECTING, "Buscando el directo");
		long status = 0;
		char *page = tc_http("GET", page_url, YT_HEADERS, NULL, &status);
		char *video = NULL, *ver = NULL, *cont = NULL;
		bool live = page && status == 200 && yt_find_live(page, &video, &ver, &cont);
		bfree(page);
		if (!live) {
			bfree(video);
			bfree(ver);
			bfree(cont);
			tc_conn_status(c, status == 404 ? TC_ST_ERROR : TC_ST_WAITING_LIVE,
				       status == 404 ? "El canal de YouTube no existe" : "Esperando a que empiece el directo");
			if (!tc_conn_sleep(c, 60000))
				break;
			continue;
		}
		tc_conn_status(c, TC_ST_CONNECTED, "Conectado (beta)");
		int fails = 0;
		uint64_t next_viewers = 0;
		while (!tc_conn_stopping(c) && cont && fails < 5) {
			if (video && *video && os_gettime_ns() >= next_viewers) { /* cada minuto */
				next_viewers = os_gettime_ns() + 60000000000ULL;
				tc_conn_viewers(c, yt_viewers(video, ver));
			}
			struct dstr body = {0};
			dstr_printf(&body,
				    "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"%s\",\"hl\":\"es\"}},\"continuation\":\"%s\"}",
				    ver, cont);
			char *resp = tc_http("POST", "https://www.youtube.com/youtubei/v1/live_chat/get_live_chat?prettyPrint=false",
					     YT_HEADERS "\r\nContent-Type: application/json", body.array, &status);
			dstr_free(&body);
			obs_data_t *d = resp && status == 200 ? obs_data_create_from_json(resp) : NULL;
			bfree(resp);
			obs_data_t *cc = d ? obs_data_get_obj(d, "continuationContents") : NULL;
			obs_data_t *lc = cc ? obs_data_get_obj(cc, "liveChatContinuation") : NULL;
			int wait = 3000;
			if (!lc) {
				fails++;
				wait = 5000 * fails;
			} else {
				fails = 0;
				obs_data_array_t *acts = obs_data_get_array(lc, "actions");
				size_t n = obs_data_array_count(acts);
				for (size_t i = 0; i < n; i++) {
					obs_data_t *a = obs_data_array_item(acts, i);
					handle_action(c, a);
					obs_data_release(a);
				}
				obs_data_array_release(acts);
				/* siguiente continuation */
				bfree(cont);
				cont = NULL;
				obs_data_array_t *conts = obs_data_get_array(lc, "continuations");
				obs_data_t *c0 = obs_data_array_count(conts) ? obs_data_array_item(conts, 0) : NULL;
				static const char *kinds[] = {"invalidationContinuationData", "timedContinuationData",
							      "reloadContinuationData", "liveChatReplayContinuationData"};
				for (size_t k = 0; c0 && k < 4 && !cont; k++) {
					obs_data_t *kd = obs_data_get_obj(c0, kinds[k]);
					if (kd) {
						const char *s = obs_data_get_string(kd, "continuation");
						if (*s)
							cont = bstrdup(s);
						long long to = obs_data_get_int(kd, "timeoutMs");
						/* YouTube sugiere hasta 10 s; se pide antes para que el chat no vaya a golpes */
						if (to > 0)
							wait = to < 2500 ? (int)to : 2500;
					}
					obs_data_release(kd);
				}
				obs_data_release(c0);
				obs_data_array_release(conts);
				if (!cont)
					tc_conn_status(c, TC_ST_WAITING_LIVE, "El directo ha terminado");
			}
			obs_data_release(lc);
			obs_data_release(cc);
			obs_data_release(d);
			if (!tc_conn_sleep(c, wait))
				break;
		}
		bfree(video);
		bfree(ver);
		bfree(cont);
		if (!tc_conn_sleep(c, 10000))
			break;
	}
	bfree(page_url);
	tc_conn_status(c, TC_ST_STOPPED, "Parado");
}
