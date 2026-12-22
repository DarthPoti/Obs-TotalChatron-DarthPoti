/* TotalChatron by DarthPoti - centro de mensajes
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Todos los mensajes (de cualquier red, de prueba o de la demo) pasan por
 * tc_hub_push: filtros, historial para el panel, fuentes en escena, voz y
 * la senal "totalchatron_message" para el resto de la gama Tron
 * (WelcomeTron lee de aqui los nombres de todas las redes).
 *
 * Candados: los conectores llaman con su candado cogido, asi que aqui
 * nunca se para un conector con el candado del centro cogido. */
#include <obs-module.h>
#include <util/platform.h>
#include <util/threading.h>
#include <util/dstr.h>
#include <ctype.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include "hub.h"
#include "emotes3p.h"
#include "poll.h"
#include "config.h"
#include "chat-source.h"
#include "version.h"

#define HIST_MAX 500

struct hist_extra {
	char id[96];
	char user_id[96];
	char user_low[96];
};

struct slot {
	int platform;
	char channel[128];
	char key[128];
	bool enabled;
	tc_conn_t *conn;
	int status;
	char text[160];
	long long viewers; /* -1 = no se sabe */
};

static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static struct tc_ui_msg hist[HIST_MAX];
static struct hist_extra hext[HIST_MAX];
static uint64_t next_seq = 1; /* seq del proximo mensaje */
static struct slot slots[TC_MAX_CHANNELS];
static int num_slots;
static int counts[TC_PLATFORM_COUNT];
static bool paused;
static struct tc_config cfg; /* copia para filtrar sin pedirla cada vez */
static long test_n;
static bool signal_added;

void (*tc_hub_voice_say)(const char *text, int rate, int volume);

static const char *plat_id[TC_PLATFORM_COUNT] = {"twitch", "kick", "youtube", "tiktok", "starvios"};

static void copy(char *dst, size_t n, const char *src)
{
	snprintf(dst, n, "%s", src ? src : "");
}

static void lower(char *dst, size_t n, const char *src)
{
	size_t i = 0;
	for (; src && src[i] && i < n - 1; i++)
		dst[i] = (char)tolower((unsigned char)src[i]);
	dst[i] = 0;
}

/* ¿aparece alguna palabra de la lista (separada por comas) en text? */
static bool list_hit(const char *list, const char *text_low, bool whole)
{
	const char *p = list;
	while (p && *p) {
		const char *e = strchr(p, ',');
		size_t n = e ? (size_t)(e - p) : strlen(p);
		while (n && isspace((unsigned char)*p)) {
			p++;
			n--;
		}
		while (n && isspace((unsigned char)p[n - 1]))
			n--;
		if (n && n < 96) {
			char w[96];
			lower(w, n + 1, p);
			if (whole ? !strcmp(w, text_low) : strstr(text_low, w) != NULL)
				return true;
		}
		p = e ? e + 1 : NULL;
	}
	return false;
}

static const char *bots = "nightbot,streamelements,moobot,streamlabs,fossabot,wizebot,botrix,botrixoficial,kickbot,"
			  "sery_bot,soundalerts,streamerbot,pokemoncommunitygame,commanderroot";

static bool filtered(const tc_msg_t *m, const char *user_low)
{
	const struct tc_config *c = &cfg;
	if (m->platform >= 0 && m->platform < TC_PLATFORM_COUNT && !c->show_platform[m->platform])
		return true;
	if ((m->kind == TC_EV_NOTICE || m->kind == TC_EV_PAID) && !c->show_events)
		return true;
	if (m->flags & (TC_F_TEST | TC_F_HIGHLIGHT))
		return false;
	if (list_hit(c->blocked_users, user_low, true))
		return true;
	if (c->hide_bots && list_hit(bots, user_low, true))
		return true;
	const char *t = m->text ? m->text : "";
	if (m->kind == TC_EV_CHAT && c->hide_commands && t[0] == '!')
		return true;
	struct dstr low = {0};
	dstr_copy(&low, t);
	for (size_t i = 0; i < low.len; i++)
		low.array[i] = (char)tolower((unsigned char)low.array[i]);
	bool hit = (c->blocked_words[0] && low.array && list_hit(c->blocked_words, low.array, false)) ||
		   (c->hide_links && low.array &&
		    (strstr(low.array, "http://") || strstr(low.array, "https://") || strstr(low.array, "www.")));
	dstr_free(&low);
	return hit;
}

/* ------------------------------------------------------------ voz */

static bool voice_wants(const struct tc_ui_msg *u)
{
	if (!cfg.voice_on || !tc_hub_voice_say || paused)
		return false;
	bool event = u->kind == TC_EV_NOTICE || u->kind == TC_EV_PAID;
	switch (cfg.voice_mode) {
	case TC_VOICE_EVENTS:
		return event;
	case TC_VOICE_MODS_SUBS:
		return event || (u->flags & (TC_F_OWNER | TC_F_MOD | TC_F_VIP | TC_F_SUB));
	default:
		return true;
	}
}

/* Texto hablado: sin emotes ni enlaces; "fulano dice: ..." si se pide */
static void voice_line(const struct tc_ui_msg *u, struct dstr *out)
{
	struct dstr t = {0};
	size_t pos = 0, len = strlen(u->text);
	for (int i = 0; i <= u->num_emotes; i++) {
		size_t s = i < u->num_emotes ? (size_t)u->emotes[i].start : len;
		if (s > pos && s <= len)
			dstr_ncat(&t, u->text + pos, s - pos);
		if (i == u->num_emotes)
			break;
		pos = (size_t)u->emotes[i].start + (size_t)u->emotes[i].len;
	}
	if (t.array && (strstr(t.array, "http://") || strstr(t.array, "https://")))
		dstr_copy(&t, obs_module_text("Voz.Enlace"));
	const char *body = t.array ? t.array : "";
	bool only_space = true;
	for (const char *c = body; *c; c++)
		if (!isspace((unsigned char)*c))
			only_space = false;
	if (only_space && !u->amount[0]) {
		dstr_free(&t);
		return;
	}
	if (cfg.voice_names && u->kind == TC_EV_CHAT)
		dstr_printf(out, obs_module_text("Voz.Dice"), u->user, body);
	else if (u->amount[0])
		dstr_printf(out, "%s. %s %s", u->user, u->amount, body);
	else
		dstr_copy(out, body);
	dstr_free(&t);
}

static void say(const struct tc_ui_msg *u)
{
	struct dstr line = {0};
	voice_line(u, &line);
	if (line.len && tc_hub_voice_say)
		tc_hub_voice_say(line.array, cfg.voice_rate, cfg.voice_volume);
	dstr_free(&line);
}

/* ------------------------------------------------------------ senal gama Tron */

static void add_signal(void)
{
	signal_handler_t *sh = obs_get_signal_handler();
	if (!sh || signal_added)
		return;
	signal_handler_add(sh, "void totalchatron_message(string platform, string channel, string user, "
			       "string user_id, string text, int kind, int flags)");
	signal_added = true;
}

static void emit_signal(const tc_msg_t *m)
{
	signal_handler_t *sh = obs_get_signal_handler();
	if (!sh || !signal_added || (m->flags & (TC_F_TEST | TC_F_HIGHLIGHT)))
		return;
	struct calldata cd;
	calldata_init(&cd);
	calldata_set_string(&cd, "platform", plat_id[m->platform]);
	calldata_set_string(&cd, "channel", m->channel ? m->channel : "");
	calldata_set_string(&cd, "user", m->user ? m->user : "");
	calldata_set_string(&cd, "user_id", m->user_id ? m->user_id : "");
	calldata_set_string(&cd, "text", m->text ? m->text : "");
	calldata_set_int(&cd, "kind", m->kind);
	calldata_set_int(&cd, "flags", m->flags);
	signal_handler_signal(sh, "totalchatron_message", &cd);
	calldata_free(&cd);
}

/* ------------------------------------------------------------ entrada */

static void mark_hidden_locked(const char *id, const char *user_id)
{
	for (int i = 0; i < HIST_MAX; i++) {
		if (!hist[i].seq)
			continue;
		if ((id && *id && !strcmp(hext[i].id, id)) || (user_id && *user_id && !strcmp(hext[i].user_id, user_id)))
			hist[i].hidden = true;
	}
}

static void slot_status(int si, const tc_msg_t *m)
{
	pthread_mutex_lock(&mtx);
	if (si >= 0 && si < num_slots) {
		slots[si].status = m->status;
		if (m->status != TC_ST_CONNECTED) /* sin conexion o sin directo: no se sabe */
			slots[si].viewers = -1;
		copy(slots[si].text, sizeof(slots[si].text), m->status_text);
	}
	pthread_mutex_unlock(&mtx);
}

/* Mensajes ya recibidos (por id de la red): una reconexion o una red que
 * manda lo mismo dos veces no lo duplica. Con el candado cogido. */
#define SEEN_MAX 512
static uint64_t seen_ids[SEEN_MAX];
static int seen_pos;

static bool seen_locked(const tc_msg_t *m)
{
	if (!m->id || !*m->id || (m->flags & (TC_F_TEST | TC_F_HIGHLIGHT)))
		return false;
	uint64_t h = 1469598103934665603ULL ^ (uint64_t)(m->platform + 1);
	for (const char *p = m->id; *p; p++)
		h = (h ^ (uint8_t)*p) * 1099511628211ULL;
	h = (h ^ (uint8_t)m->kind) * 1099511628211ULL;
	if (!h)
		h = 1;
	for (int i = 0; i < SEEN_MAX; i++)
		if (seen_ids[i] == h)
			return true;
	seen_ids[seen_pos] = h;
	seen_pos = (seen_pos + 1) % SEEN_MAX;
	return false;
}

void tc_hub_push(const tc_msg_t *m)
{
	if (!m || m->platform < 0 || m->platform >= TC_PLATFORM_COUNT)
		return;
	if (m->kind == TC_EV_STATUS || m->kind == TC_EV_VIEWERS)
		return;
	if (m->kind == TC_EV_DELETE_MSG || m->kind == TC_EV_DELETE_USER || m->kind == TC_EV_CLEAR) {
		pthread_mutex_lock(&mtx);
		if (m->kind == TC_EV_CLEAR) {
			for (int i = 0; i < HIST_MAX; i++)
				if (hist[i].seq && hist[i].platform == (int)m->platform)
					hist[i].hidden = true;
		} else {
			mark_hidden_locked(m->kind == TC_EV_DELETE_MSG ? m->target_id : NULL,
					   m->kind == TC_EV_DELETE_USER ? m->target_id : NULL);
		}
		pthread_mutex_unlock(&mtx);
		tc_chat_sources_broadcast(m);
		return;
	}

	char user_low[96];
	lower(user_low, sizeof(user_low), m->user);
	struct tc_ui_msg u;
	memset(&u, 0, sizeof(u));
	u.platform = m->platform;
	u.kind = m->kind;
	u.flags = m->flags;
	u.time_ms = (int64_t)time(NULL) * 1000;
	copy(u.user, sizeof(u.user), m->user);
	copy(u.color, sizeof(u.color), m->color);
	copy(u.text, sizeof(u.text), m->text && *m->text ? m->text : m->status_text);
	copy(u.amount, sizeof(u.amount), m->amount_text);
	copy(u.channel, sizeof(u.channel), m->channel);
	size_t tlen = strlen(u.text);
	for (size_t i = 0; i < m->num_emotes && u.num_emotes < TC_UI_MAX_EMOTES; i++) {
		if (m->emotes[i].start + m->emotes[i].len > tlen)
			break; /* texto recortado: el resto de emotes no cabe */
		struct tc_ui_emote *e = &u.emotes[u.num_emotes++];
		e->start = (int)m->emotes[i].start;
		e->len = (int)m->emotes[i].len;
		copy(e->url, sizeof(e->url), m->emotes[i].url);
	}

	bool show, speak, is_paused;
	pthread_mutex_lock(&mtx);
	if (seen_locked(m)) {
		pthread_mutex_unlock(&mtx);
		return;
	}
	u.filtered = filtered(m, user_low);
	u.seq = next_seq++;
	int at = (int)(u.seq % HIST_MAX);
	hist[at] = u;
	copy(hext[at].id, sizeof(hext[at].id), m->id);
	copy(hext[at].user_id, sizeof(hext[at].user_id), m->user_id);
	copy(hext[at].user_low, sizeof(hext[at].user_low), user_low);
	if (!(m->flags & (TC_F_TEST | TC_F_HIGHLIGHT)))
		counts[m->platform]++;
	is_paused = paused;
	show = !u.filtered && !is_paused;
	speak = !u.filtered && voice_wants(&u);
	pthread_mutex_unlock(&mtx);

	tc_poll_message(m); /* votos de la encuesta (aunque el mensaje este filtrado) */
	if (show)
		tc_chat_sources_broadcast(m);
	if (speak)
		say(&u);
	if (!list_hit(cfg.blocked_users, user_low, true))
		emit_signal(m);
}

/* ------------------------------------------------------------ conexiones */

static void on_conn_msg(void *data, const tc_msg_t *m)
{
	int si = (int)(intptr_t)data;
	if (m->kind == TC_EV_STATUS) {
		slot_status(si, m);
		return;
	}
	if (m->kind == TC_EV_VIEWERS) {
		pthread_mutex_lock(&mtx);
		if (si >= 0 && si < num_slots)
			slots[si].viewers = (long long)m->amount;
		pthread_mutex_unlock(&mtx);
		return;
	}
	tc_hub_push(m);
}

void tc_hub_apply_config(void)
{
	struct tc_config c;
	tc_config_get(&c);
	tc_conn_t *old[TC_MAX_CHANNELS] = {0};
	bool same = false;

	pthread_mutex_lock(&mtx);
	cfg = c;
	same = num_slots == c.num_ch;
	for (int i = 0; same && i < c.num_ch; i++)
		same = slots[i].platform == c.ch[i].platform && slots[i].enabled == c.ch[i].enabled &&
		       !strcmp(slots[i].channel, c.ch[i].channel) && !strcmp(slots[i].key, c.ch[i].key);
	if (!same) {
		for (int i = 0; i < num_slots; i++) {
			old[i] = slots[i].conn;
			slots[i].conn = NULL;
		}
		num_slots = c.num_ch;
		for (int i = 0; i < num_slots; i++) {
			slots[i].platform = c.ch[i].platform;
			copy(slots[i].channel, sizeof(slots[i].channel), c.ch[i].channel);
			copy(slots[i].key, sizeof(slots[i].key), c.ch[i].key);
			slots[i].enabled = c.ch[i].enabled;
			slots[i].status = c.ch[i].enabled ? TC_ST_CONNECTING : TC_ST_STOPPED;
			slots[i].text[0] = 0;
			slots[i].viewers = -1;
		}
	}
	pthread_mutex_unlock(&mtx);

	tc_chat_sources_set_style(&c);
	if (same)
		return;
	/* parar fuera del candado: un conector puede estar esperandolo */
	for (int i = 0; i < TC_MAX_CHANNELS; i++)
		if (old[i])
			tc_conn_stop(old[i]);
	for (int i = 0; i < c.num_ch; i++) {
		if (!c.ch[i].enabled)
			continue;
		tc_conn_t *cn = tc_conn_start((tc_platform_t)c.ch[i].platform, c.ch[i].channel, c.ch[i].key, on_conn_msg,
					      (void *)(intptr_t)i);
		pthread_mutex_lock(&mtx);
		slots[i].conn = cn;
		pthread_mutex_unlock(&mtx);
	}
	blog(LOG_INFO, "[TotalChatron] %d canales configurados", c.num_ch);
}

void tc_hub_init(void)
{
	add_signal();
	tc_hub_apply_config(); /* ajustes ya cargados (tc_config_load) */
}

void tc_hub_shutdown(void)
{
	tc_emotes3p_shutdown();
	tc_poll_shutdown();
	tc_conn_t *old[TC_MAX_CHANNELS] = {0};
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < num_slots; i++) {
		old[i] = slots[i].conn;
		slots[i].conn = NULL;
	}
	num_slots = 0;
	pthread_mutex_unlock(&mtx);
	for (int i = 0; i < TC_MAX_CHANNELS; i++)
		if (old[i])
			tc_conn_stop(old[i]);
}

/* ------------------------------------------------------------ panel */

int tc_hub_messages_since(uint64_t seq, struct tc_ui_msg *out, int max)
{
	int n = 0;
	pthread_mutex_lock(&mtx);
	uint64_t first = next_seq > HIST_MAX ? next_seq - HIST_MAX : 1;
	if (seq + 1 > first)
		first = seq + 1;
	/* los cambios de oculto/destacado de mensajes ya vistos no se repiten:
	 * el panel los pide de nuevo con seq mas bajo si los necesita */
	for (uint64_t s = first; s < next_seq && n < max; s++) {
		const struct tc_ui_msg *u = &hist[s % HIST_MAX];
		if (u->seq == s)
			out[n++] = *u;
	}
	pthread_mutex_unlock(&mtx);
	return n;
}

int tc_hub_status(struct tc_ui_status *out, int max)
{
	int n = 0;
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < num_slots && n < max; i++, n++) {
		out[n].platform = slots[i].platform;
		copy(out[n].channel, sizeof(out[n].channel), slots[i].channel);
		out[n].enabled = slots[i].enabled;
		out[n].status = slots[i].status;
		copy(out[n].text, sizeof(out[n].text), slots[i].text);
		out[n].viewers = slots[i].enabled ? slots[i].viewers : -1;
		const char *fake = getenv("TOTALCHATRON_ESPECTADORES"); /* pruebas */
		if (fake && *fake) {
			long long v[TC_PLATFORM_COUNT] = {-1, -1, -1, -1, -1};
			sscanf(fake, "%lld,%lld,%lld,%lld,%lld", &v[0], &v[1], &v[2], &v[3], &v[4]);
			out[n].viewers = slots[i].platform >= 0 && slots[i].platform < TC_PLATFORM_COUNT ? v[slots[i].platform] : -1;
		}
	}
	pthread_mutex_unlock(&mtx);
	return n;
}

/* Espectadores por red (suma de sus canales; -1 = ninguno conocido) y total */
long long tc_hub_viewers(long long out[TC_PLATFORM_COUNT])
{
	long long total = -1;
	for (int p = 0; p < TC_PLATFORM_COUNT; p++)
		out[p] = -1;
	/* pruebas (capturas): TOTALCHATRON_ESPECTADORES="tw,kk,yt,tt,sv" (-1 = no sale) */
	const char *fake = getenv("TOTALCHATRON_ESPECTADORES");
	if (fake && *fake) {
		long long v[TC_PLATFORM_COUNT] = {-1, -1, -1, -1, -1};
		sscanf(fake, "%lld,%lld,%lld,%lld,%lld", &v[0], &v[1], &v[2], &v[3], &v[4]);
		for (int p = 0; p < TC_PLATFORM_COUNT; p++) {
			out[p] = v[p];
			if (v[p] >= 0)
				total = (total < 0 ? 0 : total) + v[p];
		}
		return total;
	}
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < num_slots; i++) {
		if (!slots[i].enabled || slots[i].viewers < 0)
			continue;
		int p = slots[i].platform;
		out[p] = (out[p] < 0 ? 0 : out[p]) + slots[i].viewers;
		total = (total < 0 ? 0 : total) + slots[i].viewers;
	}
	pthread_mutex_unlock(&mtx);
	return total;
}

void tc_hub_counts(int out[TC_PLATFORM_COUNT])
{
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < TC_PLATFORM_COUNT; i++)
		out[i] = counts[i];
	pthread_mutex_unlock(&mtx);
}

void tc_hub_set_paused(bool p)
{
	pthread_mutex_lock(&mtx);
	paused = p;
	pthread_mutex_unlock(&mtx);
}

bool tc_hub_paused(void)
{
	pthread_mutex_lock(&mtx);
	bool p = paused;
	pthread_mutex_unlock(&mtx);
	return p;
}

void tc_hub_clear(void)
{
	tc_msg_t m = {0};
	m.kind = TC_EV_CLEAR;
	tc_chat_sources_broadcast(&m);
}

/* Copia el mensaje seq (si sigue en el historial) */
static bool get(uint64_t seq, struct tc_ui_msg *u, struct hist_extra *x)
{
	pthread_mutex_lock(&mtx);
	const struct tc_ui_msg *h = &hist[seq % HIST_MAX];
	bool ok = seq && h->seq == seq;
	if (ok) {
		*u = *h;
		*x = hext[seq % HIST_MAX];
	}
	pthread_mutex_unlock(&mtx);
	return ok;
}

static void set_flag(uint64_t seq, bool hidden, bool highlighted)
{
	pthread_mutex_lock(&mtx);
	struct tc_ui_msg *h = &hist[seq % HIST_MAX];
	if (h->seq == seq) {
		h->hidden |= hidden;
		h->highlighted |= highlighted;
	}
	pthread_mutex_unlock(&mtx);
}

bool tc_hub_highlight(uint64_t seq)
{
	struct tc_ui_msg u;
	struct hist_extra x;
	if (!get(seq, &u, &x))
		return false;
	tc_msg_t m = {0};
	m.platform = (tc_platform_t)u.platform;
	m.kind = (tc_event_t)u.kind;
	m.flags = u.flags | TC_F_HIGHLIGHT;
	char id[128];
	snprintf(id, sizeof(id), "destacado-%llu", (unsigned long long)seq);
	m.id = id;
	m.user = u.user;
	m.user_id = x.user_id;
	m.color = u.color;
	m.text = u.text;
	m.amount_text = u.amount;
	m.channel = u.channel;
	tc_emote_t em[TC_UI_MAX_EMOTES];
	for (int i = 0; i < u.num_emotes; i++) {
		em[i].start = (size_t)u.emotes[i].start;
		em[i].len = (size_t)u.emotes[i].len;
		em[i].url = u.emotes[i].url;
	}
	m.emotes = em;
	m.num_emotes = (size_t)u.num_emotes;
	tc_chat_sources_broadcast(&m); /* aunque este en pausa o filtrado */
	set_flag(seq, false, true);
	return true;
}

bool tc_hub_hide(uint64_t seq)
{
	struct tc_ui_msg u;
	struct hist_extra x;
	if (!get(seq, &u, &x))
		return false;
	tc_msg_t m = {0};
	m.platform = (tc_platform_t)u.platform;
	m.kind = TC_EV_DELETE_MSG;
	m.target_id = x.id;
	tc_chat_sources_broadcast(&m);
	set_flag(seq, true, false);
	return true;
}

bool tc_hub_mute_user(uint64_t seq)
{
	struct tc_ui_msg u;
	struct hist_extra x;
	if (!get(seq, &u, &x) || !x.user_low[0])
		return false;
	tc_config_block_user(x.user_low);
	pthread_mutex_lock(&mtx);
	tc_config_get(&cfg);
	mark_hidden_locked(NULL, x.user_id);
	pthread_mutex_unlock(&mtx);
	tc_msg_t m = {0};
	m.platform = (tc_platform_t)u.platform;
	m.kind = TC_EV_DELETE_USER;
	m.target_id = x.user_id;
	tc_chat_sources_broadcast(&m);
	return true;
}

bool tc_hub_speak(uint64_t seq)
{
	struct tc_ui_msg u;
	struct hist_extra x;
	if (!get(seq, &u, &x) || !tc_hub_voice_say)
		return false;
	say(&u);
	return true;
}

void tc_hub_test_message(int platform, int kind)
{
	static const char *users[] = {"PixelPanda", "Clara Vega", "lucia.plays", "Toni_RS"};
	if (platform < 0 || platform >= TC_PLATFORM_COUNT)
		platform = 0;
	long n = os_atomic_inc_long(&test_n);
	tc_msg_t m = {0};
	m.platform = (tc_platform_t)platform;
	m.kind = kind == TC_EV_NOTICE || kind == TC_EV_PAID ? (tc_event_t)kind : TC_EV_CHAT;
	m.flags = TC_F_TEST | (n % 3 == 1 ? TC_F_SUB : n % 3 == 2 ? TC_F_MOD : 0);
	char id[48];
	snprintf(id, sizeof(id), "prueba-%ld", n);
	m.id = id;
	m.user = (char *)users[n % 4];
	m.user_id = (char *)users[n % 4];
	m.channel = "prueba";
	m.text = (char *)obs_module_text(m.kind == TC_EV_NOTICE ? "Prueba.Aviso"
					 : m.kind == TC_EV_PAID ? "Prueba.Pago"
								: "Prueba.Chat");
	m.amount_text = m.kind == TC_EV_PAID ? "5,00 EUR" : NULL;
	tc_hub_push(&m);
}

/* Voto de prueba (panel, pestana Encuesta): alguien de una red al azar vota
 * una opcion al azar y sale en el chat como mensaje de prueba */
void tc_hub_test_vote(void)
{
	static const char *users[] = {"PixelPanda", "Clara Vega", "lucia.plays", "Toni_RS", "NachoGG", "Martazz"};
	struct tc_ui_poll p;
	tc_poll_get(&p);
	if (p.state != TC_POLL_OPEN || p.num_options < 1)
		return;
	long n = os_atomic_inc_long(&test_n);
	uint64_t r = os_gettime_ns() / 1000;
	tc_msg_t m = {0};
	m.platform = (tc_platform_t)(r % TC_PLATFORM_COUNT);
	m.kind = TC_EV_CHAT;
	m.flags = TC_F_TEST;
	char id[48], text[4] = {0};
	snprintf(id, sizeof(id), "prueba-%ld", n);
	text[0] = (char)('1' + (int)((r / 7) % (uint64_t)p.num_options));
	m.id = id;
	m.user = (char *)users[n % 6];
	m.user_id = id;
	m.channel = "prueba";
	m.text = text;
	tc_hub_push(&m);
}
