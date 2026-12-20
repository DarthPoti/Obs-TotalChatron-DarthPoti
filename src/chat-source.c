/* TotalChatron by DarthPoti - fuente nativa "chat en escena"
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sin navegador por dentro. Cada mensaje se dibuja UNA vez como tarjeta
 * (parte Qt, en un hilo propio: raster-qt.cpp) y se sube como textura. Por
 * fotograma solo se pintan rectangulos: casi nada de CPU. Los emotes
 * animados (GIF) van encima como texturas propias de libobs que avanzan con
 * el tiempo. Estilo Tactico con fondo Placa. */
#include <obs-module.h>
#include <graphics/vec4.h>
#include <graphics/math-defs.h>
#include <util/platform.h>
#include <util/threading.h>
#include <util/darray.h>
#include <util/dstr.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>

#include "chat.h"
#include "http.h"
#include "chat-source.h"
#include "emote-img.h"
#include "qtbridge.h"
#include "config.h"
#include "hub.h"

/* ------------------------------------------------------------ estilo */

/* Entradas de cada estilo (diseno de Patricia, < 0,5 s) */
enum anim {
	AN_SLIDE,  /* desliza 24 px desde la izquierda, 220 ms */
	AN_NEON,   /* fundido + encendido, 400 ms */
	AN_POP,    /* escala 0,85 -> 1 con rebote, 260 ms */
	AN_FADE,   /* fundido 150 ms */
	AN_NONE,   /* Visor: sin animacion (accesibilidad) */
	AN_RISE,   /* sube 24 px + fundido, 260 ms */
	AN_TYPE,   /* tecleo de izquierda a derecha, 18 ms por letra (max 600) */
	AN_HOLO,   /* barrido de arriba abajo con borde brillante, 500 ms */
	AN_SWEEP,  /* barra roja que barre y destapa, 280 ms */
	AN_FLASH,  /* destello blanco + desliza 14 px, 180 ms */
	AN_GLITCH, /* cortes y saltos de senal rota, 320 ms */
};

struct tc_style {
	int width, height, font_px, gap, max_msgs, pad_x, pad_y, radius;
	uint32_t bg, text;
	int fade_top;
	float enter_s;
	char style[32], background[32];
	int card_w;    /* ancho maximo de cada mensaje */
	int margin;    /* margen dentro de la fuente */
	int anim;      /* enum anim */
	bool ticker;   /* Teletipo: franja horizontal */
	int hdr;       /* alto reservado arriba para la barra de espectadores (0 = sin ella) */
};

static const struct tc_style default_style = {
	.width = 560, .height = 900, .font_px = 17, .gap = 6, .max_msgs = 9,
	.pad_x = 11, .pad_y = 7, .radius = 6,
	.bg = 0xE011161D, .text = 0xFFE6EBF0,
	.fade_top = 48, .enter_s = 0.22f,
	.style = "tactico", .background = "placa",
	.card_w = 560, .margin = 0, .anim = AN_SLIDE, .ticker = false,
};

/* ajustes de la pestana Estilos (los pone el panel); cada fuente les aplica
 * los suyos (tamano de letra y disposicion, en sus propiedades de OBS) */
static struct tc_config g_cfg;
static bool g_cfg_set;

enum { LAYOUT_STYLE = 0, LAYOUT_VERTICAL = 1, LAYOUT_HORIZONTAL = 2 };
#define RECENT_MAX 40

/* ------------------------------------------------------------ datos */

struct emote_ref {
	float x, y, w, h;
	char *path; /* local; NULL si no se pudo descargar */
};

struct pending_msg {
	tc_platform_t platform;
	tc_event_t kind;
	char *id, *user, *user_id, *color, *text, *amount;
	uint32_t flags;
	struct tc_raster_emote_in *em_pos;
	char **em_url;
	int num_emotes;
	struct pending_msg *next;
};

struct card {
	char *id, *user_id;
	uint8_t *rgba; /* hasta subirla a la GPU */
	int w, h;
	gs_texture_t *tex;
	struct emote_ref *emotes;
	int num_emotes;
	double born; /* reloj de la fuente cuando se mostro */
	float y;     /* posicion animada (-1 = aun sin colocar) */
	float x;     /* Teletipo: posicion horizontal */
	int chars;   /* letras del texto (tecleo de Terminal) */
	bool instant; /* redibujada al cambiar el estilo: sin animacion de entrada */
	bool gone;
};

struct emote_tex {
	char *path;
	tc_img_t *img; /* NULL: no se pudo cargar (no se dibuja) */
	bool ready;
};

struct tc_chat_source {
	obs_source_t *src;
	struct tc_style st;
	int font_over; /* 0 = la letra de la pestana Estilos */
	int layout;    /* LAYOUT_* */
	bool viewers;  /* barra de espectadores encima */
	/* barra de espectadores: la dibuja el hilo de dibujo, la sube el de video */
	uint8_t *hdr_rgba;
	int hdr_w, hdr_h;
	bool hdr_new, hdr_clear;
	gs_texture_t *hdr_tex;
	int hdr_tex_w, hdr_tex_h;
	struct pending_msg *recent[RECENT_MAX]; /* ultimos mensajes, para redibujarlos */
	int n_recent;
	bool restyle; /* el estilo ha cambiado: redibujar lo que se ve */
	pthread_mutex_t mtx; /* pending, ready, borrados */
	os_event_t *wake;
	struct pending_msg *head, *tail;
	int n_pending;
	DARRAY(struct card *) ready;
	DARRAY(char *) del_ids;
	DARRAY(char *) del_users;
	bool clear_all;
	pthread_t worker;
	bool worker_ok;
	volatile long quit;

	/* solo hilo de video */
	DARRAY(struct card *) shown;
	DARRAY(struct emote_tex) emotes;
	double clock;
	double ticker_clock; /* Teletipo: reloj del ultimo paso */

	/* metricas para la prueba (las escribe el hilo de dibujo) */
	volatile long rendered;
	double raster_ms;
};

static void pending_free(struct pending_msg *p)
{
	bfree(p->id);
	bfree(p->user);
	bfree(p->user_id);
	bfree(p->color);
	bfree(p->text);
	bfree(p->amount);
	for (int i = 0; i < p->num_emotes; i++)
		bfree(p->em_url[i]);
	bfree(p->em_url);
	bfree(p->em_pos);
	bfree(p);
}

static void card_free(struct card *c)
{
	if (!c)
		return;
	if (c->tex)
		gs_texture_destroy(c->tex); /* con el contexto grafico cogido */
	bfree(c->id);
	bfree(c->user_id);
	bfree(c->rgba);
	for (int i = 0; i < c->num_emotes; i++)
		bfree(c->emotes[i].path);
	bfree(c->emotes);
	bfree(c);
}

static void strv_free(char **v, size_t n)
{
	for (size_t i = 0; i < n; i++)
		bfree(v[i]);
}

/* ------------------------------------------------------------ emotes en disco */

static char *cache_dir(void)
{
	char *p = os_get_config_path_ptr("obs-studio/plugin_config/totalchatron/emotes");
	if (!p)
		return NULL;
	os_mkdirs(p);
	return p;
}

/* Descarga (una vez) y devuelve la ruta local con la extension buena */
char *tc_emote_fetch(const char *url)
{
	static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
	if (!url || !*url)
		return NULL;
	if (url[0] == '/' || (url[0] && url[1] == ':'))
		return bstrdup(url); /* archivo local (pruebas) */
	uint64_t hsh = 1469598103934665603ULL; /* FNV-1a */
	for (const unsigned char *c = (const unsigned char *)url; *c; c++)
		hsh = (hsh ^ *c) * 1099511628211ULL;
	char *dir = cache_dir();
	if (!dir)
		return NULL;
	struct dstr base = {0};
	dstr_printf(&base, "%s/%016llx", dir, (unsigned long long)hsh);
	bfree(dir);
	pthread_mutex_lock(&m);
	static const char *exts[] = {".gif", ".png", ".webp", ".jpg"};
	for (size_t i = 0; i < 4; i++) {
		struct dstr p = {0};
		dstr_printf(&p, "%s%s", base.array, exts[i]);
		if (os_file_exists(p.array)) {
			pthread_mutex_unlock(&m);
			dstr_free(&base);
			return p.array;
		}
		dstr_free(&p);
	}
	long status = 0;
	size_t len = 0;
	char *data = tc_http_ex("GET", url, NULL, NULL, &status, &len, NULL, NULL);
	char *out = NULL;
	if (data && status == 200 && len >= 8) {
		const char *ext = !memcmp(data, "GIF8", 4)     ? ".gif"
				  : !memcmp(data, "\x89PNG", 4) ? ".png"
				  : !memcmp(data, "RIFF", 4)    ? ".webp"
								: ".jpg";
		struct dstr p = {0};
		dstr_printf(&p, "%s%s", base.array, ext);
		/* os_quick_write_utf8_file escribe con el CRT de libobs (MinGW: no
		 * usar os_fopen, el FILE seria de otro CRT) */
		if (os_quick_write_utf8_file(p.array, data, len, false))
			out = p.array;
		else
			dstr_free(&p);
	}
	bfree(data);
	pthread_mutex_unlock(&m);
	dstr_free(&base);
	return out;
}

/* ------------------------------------------------------------ hilo de dibujo */

static struct card *raster(struct tc_chat_source *s, const struct pending_msg *m)
{
	const struct tc_qt_fns *qt = tc_qt();
	if (!qt->raster_card || !qt->raster_free)
		return NULL;
	pthread_mutex_lock(&s->mtx);
	struct tc_style st = s->st;
	pthread_mutex_unlock(&s->mtx);
	struct tc_raster_style rs = {
		.id = st.style, .background = st.background, .width = st.card_w, .font_px = st.font_px,
		.pad_x = st.pad_x, .pad_y = st.pad_y, .radius = st.radius,
		.bg = st.bg, .text = st.text, .font_body = "Inter", .font_label = "Oswald",
	};
	const char *label = NULL;
	uint32_t label_color = 0xFF3E8FD6;
	if (m->flags & TC_F_HIGHLIGHT) {
		label = obs_module_text("Etiqueta.Destacado");
		label_color = 0xFFE9B949;
	} else if (m->kind == TC_EV_PAID) {
		label = obs_module_text(m->platform == TC_TIKTOK ? "Etiqueta.Regalo" : "Etiqueta.Apoyo");
		label_color = 0xFFE9B949;
	} else if (m->kind == TC_EV_NOTICE) {
		label = obs_module_text("Etiqueta.Aviso");
	}
	char hhmm[8];
	time_t now = time(NULL);
	struct tm tmv;
#ifdef _WIN32
	localtime_s(&tmv, &now);
#else
	localtime_r(&now, &tmv);
#endif
	strftime(hhmm, sizeof(hhmm), "%H:%M", &tmv);
	struct tc_raster_in in = {
		.platform = m->platform, .kind = m->kind, .flags = m->flags, .time = hhmm,
		.label = label, .label_color = label_color,
		.user = m->user, .color = m->color, .text = m->text, .amount = m->amount,
		.emotes = m->em_pos, .num_emotes = m->num_emotes, .style = &rs,
	};
	struct tc_raster_out out = {0};
	if (!qt->raster_card(TC_RASTER_ABI, &in, &out) || !out.rgba || out.width <= 0 || out.height <= 0) {
		qt->raster_free(&out);
		return NULL;
	}
	struct card *c = bzalloc(sizeof(*c));
	c->id = bstrdup(m->id);
	c->user_id = bstrdup(m->user_id);
	c->w = out.width;
	c->h = out.height;
	c->rgba = bmalloc((size_t)c->w * c->h * 4);
	for (int y = 0; y < c->h; y++)
		memcpy(c->rgba + (size_t)y * c->w * 4, out.rgba + (size_t)y * out.stride, (size_t)c->w * 4);
	if (m->num_emotes > 0) {
		c->emotes = bzalloc(sizeof(struct emote_ref) * m->num_emotes);
		c->num_emotes = m->num_emotes;
		for (int i = 0; i < m->num_emotes && i < out.num_emotes; i++) {
			c->emotes[i].x = out.emotes[i].x;
			c->emotes[i].y = out.emotes[i].y;
			c->emotes[i].w = out.emotes[i].w;
			c->emotes[i].h = out.emotes[i].h;
		}
	}
	c->y = -1;
	c->x = -1;
	c->chars = (int)strlen(m->user) + (int)strlen(m->text);
	qt->raster_free(&out);
	return c;
}

/* Guarda el mensaje entre los ultimos (con el candado cogido) */
static void remember(struct tc_chat_source *s, struct pending_msg *m)
{
	m->next = NULL;
	if (s->n_recent == RECENT_MAX) {
		pending_free(s->recent[0]);
		memmove(s->recent, s->recent + 1, sizeof(s->recent[0]) * (RECENT_MAX - 1));
		s->n_recent--;
	}
	s->recent[s->n_recent++] = m;
}

static void forget_recent(struct tc_chat_source *s, const char *id, const char *user_id)
{
	for (int i = 0; i < s->n_recent;) {
		struct pending_msg *r = s->recent[i];
		if ((id && !strcmp(r->id, id)) || (user_id && !strcmp(r->user_id, user_id))) {
			pending_free(r);
			memmove(s->recent + i, s->recent + i + 1, sizeof(s->recent[0]) * (size_t)(s->n_recent - i - 1));
			s->n_recent--;
		} else {
			i++;
		}
	}
}

/* Estilo nuevo: se vuelven a dibujar los mensajes que se ven, sin animacion,
 * y sustituyen a los de antes de golpe (asi se ve el cambio al momento) */
static void redraw_recent(struct tc_chat_source *s)
{
	pthread_mutex_lock(&s->mtx);
	const int keep = s->st.ticker ? 0 : s->st.max_msgs;
	int from = s->n_recent > keep ? s->n_recent - keep : 0;
	int n = s->n_recent - from;
	struct pending_msg **list = n > 0 ? bmemdup(s->recent + from, sizeof(*list) * (size_t)n) : NULL;
	pthread_mutex_unlock(&s->mtx);
	/* los mensajes siguen siendo de s->recent: solo este hilo los libera */
	DARRAY(struct card *) cards = {0};
	for (int i = 0; i < n && !os_atomic_load_long(&s->quit); i++) {
		struct card *c = raster(s, list[i]);
		if (!c)
			continue;
		for (int k = 0; k < c->num_emotes; k++)
			c->emotes[k].path = tc_emote_fetch(list[i]->em_url[k]);
		c->instant = true;
		da_push_back(cards, &c);
	}
	bfree(list);
	pthread_mutex_lock(&s->mtx);
	for (size_t i = 0; i < s->ready.num; i++)
		card_free(s->ready.array[i]); /* aun sin textura */
	s->ready.num = 0;
	s->clear_all = true;
	for (size_t i = 0; i < cards.num; i++)
		da_push_back(s->ready, &cards.array[i]);
	pthread_mutex_unlock(&s->mtx);
	da_free(cards);
}

/* Barra de espectadores: se vuelve a dibujar solo si cambian las cifras o
 * el estilo (se mira cada segundo; los conectores las traen cada minuto) */
struct hdr_state {
	long long total, per[TC_PLATFORM_COUNT];
	struct tc_style st;
	bool on;
	uint64_t next;
};

static void header_update(struct tc_chat_source *s, struct hdr_state *h)
{
	uint64_t now = os_gettime_ns();
	pthread_mutex_lock(&s->mtx);
	struct tc_style st = s->st;
	bool on = s->viewers;
	pthread_mutex_unlock(&s->mtx);
	bool style_changed = memcmp(&st, &h->st, sizeof(st)) != 0;
	if (on == h->on && !style_changed && now < h->next)
		return;
	h->next = now + 1000000000ULL;
	if (!on) {
		if (h->on) {
			pthread_mutex_lock(&s->mtx);
			bfree(s->hdr_rgba);
			s->hdr_rgba = NULL;
			s->hdr_new = false;
			s->hdr_clear = true;
			pthread_mutex_unlock(&s->mtx);
		}
		h->on = false;
		return;
	}
	long long per[TC_PLATFORM_COUNT];
	long long total = tc_hub_viewers(per);
	if (h->on && !style_changed && total == h->total && !memcmp(per, h->per, sizeof(per)))
		return;
	const struct tc_qt_fns *qt = tc_qt();
	if (!qt->raster_viewers || !qt->raster_free)
		return;
	struct tc_raster_style rs = {
		.id = st.style, .background = st.background, .width = st.card_w, .font_px = st.font_px,
		.pad_x = st.pad_x, .pad_y = st.pad_y, .radius = st.radius,
		.bg = st.bg, .text = st.text, .font_body = "Inter", .font_label = "Oswald",
	};
	struct tc_raster_viewers_in in = {
		.style = &rs, .label = obs_module_text("Fuente.EspectadoresRotulo"), .total = total,
		.thousands = obs_module_text("Fuente.Miles"),
	};
	/* redes activas sin cifra (sin directo): salen con «—» (-2); las que no
	 * se usan no salen (-1) */
	struct tc_config cfg;
	tc_config_get(&cfg);
	bool any[TC_PLATFORM_COUNT] = {0};
	for (int i = 0; i < cfg.num_ch; i++)
		if (cfg.ch[i].enabled && cfg.ch[i].platform >= 0 && cfg.ch[i].platform < TC_PLATFORM_COUNT)
			any[cfg.ch[i].platform] = true;
	for (int i = 0; i < TC_PLATFORM_COUNT; i++)
		in.per[i] = per[i] >= 0 ? per[i] : any[i] ? -2 : -1;
	struct tc_raster_out out = {0};
	if (!qt->raster_viewers(TC_RASTER_ABI, &in, &out) || !out.rgba) {
		qt->raster_free(&out);
		return;
	}
	uint8_t *copy = bmemdup(out.rgba, (size_t)out.stride * (size_t)out.height);
	int w = out.width, hh = out.height;
	qt->raster_free(&out);
	pthread_mutex_lock(&s->mtx);
	bfree(s->hdr_rgba);
	s->hdr_rgba = copy;
	s->hdr_w = w;
	s->hdr_h = hh;
	s->hdr_new = true;
	pthread_mutex_unlock(&s->mtx);
	h->on = true;
	h->st = st;
	h->total = total;
	memcpy(h->per, per, sizeof(per));
}

static void *worker_loop(void *arg)
{
	struct tc_chat_source *s = arg;
	os_set_thread_name("totalchatron-raster");
	bool warned = false;
	struct hdr_state hdr;
	memset(&hdr, 0, sizeof(hdr));
	while (!os_atomic_load_long(&s->quit)) {
		header_update(s, &hdr);
		pthread_mutex_lock(&s->mtx);
		struct pending_msg *m = s->head;
		if (m) {
			s->head = m->next;
			if (!s->head)
				s->tail = NULL;
			s->n_pending--;
		}
		bool restyle = s->restyle;
		s->restyle = false;
		pthread_mutex_unlock(&s->mtx);
		if (restyle) {
			redraw_recent(s);
			if (m) { /* se atiende en la siguiente vuelta */
				pthread_mutex_lock(&s->mtx);
				m->next = s->head;
				s->head = m;
				if (!s->tail)
					s->tail = m;
				s->n_pending++;
				pthread_mutex_unlock(&s->mtx);
			}
			continue;
		}
		if (!m) {
			os_event_timedwait(s->wake, 250);
			continue;
		}
		uint64_t t0 = os_gettime_ns();
		struct card *c = raster(s, m);
		if (!c) {
			if (!warned)
				blog(LOG_WARNING, "[TotalChatron] no se pudo dibujar un mensaje (parte Qt)");
			warned = true;
			pending_free(m);
			continue;
		}
		s->raster_ms += (double)(os_gettime_ns() - t0) / 1e6;
		os_atomic_inc_long(&s->rendered);
		for (int i = 0; i < c->num_emotes && !os_atomic_load_long(&s->quit); i++)
			c->emotes[i].path = tc_emote_fetch(m->em_url[i]);
		pthread_mutex_lock(&s->mtx);
		remember(s, m);
		da_push_back(s->ready, &c);
		while (s->ready.num > 50) { /* chat desbocado: no acumular */
			struct card *old = s->ready.array[0];
			da_erase(s->ready, 0);
			card_free(old); /* aun sin textura */
		}
		pthread_mutex_unlock(&s->mtx);
	}
	return NULL;
}

/* ------------------------------------------------------------ API para el resto */

void tc_chat_source_push(tc_chat_source *s, const tc_msg_t *m)
{
	if (!s || !m)
		return;
	if (m->kind == TC_EV_STATUS)
		return;
	pthread_mutex_lock(&s->mtx);
	if (m->kind == TC_EV_DELETE_MSG || m->kind == TC_EV_DELETE_USER) {
		if (m->target_id) {
			if (m->kind == TC_EV_DELETE_MSG)
				forget_recent(s, m->target_id, NULL);
			else
				forget_recent(s, NULL, m->target_id);
			char *t = bstrdup(m->target_id);
			if (m->kind == TC_EV_DELETE_MSG)
				da_push_back(s->del_ids, &t);
			else
				da_push_back(s->del_users, &t);
		}
		pthread_mutex_unlock(&s->mtx);
		return;
	}
	if (m->kind == TC_EV_CLEAR) {
		s->clear_all = true;
		while (s->head) {
			struct pending_msg *n = s->head->next;
			pending_free(s->head);
			s->head = n;
		}
		s->tail = NULL;
		s->n_pending = 0;
		for (int i = 0; i < s->n_recent; i++)
			pending_free(s->recent[i]);
		s->n_recent = 0;
		pthread_mutex_unlock(&s->mtx);
		return;
	}
	pthread_mutex_unlock(&s->mtx);

	struct pending_msg *p = bzalloc(sizeof(*p));
	p->platform = m->platform;
	p->kind = m->kind;
	p->id = bstrdup(m->id ? m->id : "");
	p->user = bstrdup(m->user ? m->user : "");
	p->user_id = bstrdup(m->user_id ? m->user_id : "");
	p->color = bstrdup(m->color ? m->color : "");
	p->text = bstrdup(m->text && *m->text ? m->text : m->status_text ? m->status_text : "");
	p->amount = bstrdup(m->amount_text ? m->amount_text : "");
	p->flags = m->flags;
	if (m->num_emotes) {
		p->num_emotes = (int)m->num_emotes;
		p->em_pos = bzalloc(sizeof(*p->em_pos) * m->num_emotes);
		p->em_url = bzalloc(sizeof(char *) * m->num_emotes);
		for (size_t i = 0; i < m->num_emotes; i++) {
			p->em_pos[i].start = m->emotes[i].start;
			p->em_pos[i].len = m->emotes[i].len;
			p->em_url[i] = bstrdup(m->emotes[i].url ? m->emotes[i].url : "");
		}
	}

	pthread_mutex_lock(&s->mtx);
	if (s->tail)
		s->tail->next = p;
	else
		s->head = p;
	s->tail = p;
	s->n_pending++;
	while (s->n_pending > 200) {
		struct pending_msg *old = s->head;
		s->head = old->next;
		s->n_pending--;
		pending_free(old);
	}
	pthread_mutex_unlock(&s->mtx);
	os_event_signal(s->wake);
}

void tc_chat_source_stats(tc_chat_source *s, long *rendered, double *raster_ms)
{
	*rendered = os_atomic_load_long(&s->rendered);
	*raster_ms = s->raster_ms;
}

/* ------------------------------------------------------------ fuente OBS */

static DARRAY(struct tc_chat_source *) g_sources;
static pthread_mutex_t g_sources_mtx = PTHREAD_MUTEX_INITIALIZER;

void tc_chat_sources_broadcast(const tc_msg_t *m)
{
	pthread_mutex_lock(&g_sources_mtx);
	for (size_t i = 0; i < g_sources.num; i++)
		tc_chat_source_push(g_sources.array[i], m);
	pthread_mutex_unlock(&g_sources_mtx);
}

/* Estilo de una fuente: la pestana Estilos + lo propio de la fuente */
static struct tc_style build_style(const struct tc_config *c, int font_over, int layout, bool viewers)
{
	struct tc_style st = default_style;
	const int k = font_over > 0 ? font_over : c->font_px; /* separaciones a escala (estan a 17 px) */
	st.font_px = k;
	st.max_msgs = c->max_msgs;
	st.pad_x = st.pad_x * k / 17;
	st.pad_y = st.pad_y * k / 17;
	snprintf(st.style, sizeof(st.style), "%s", c->style);
	snprintf(st.background, sizeof(st.background), "%s", c->background);
	const char *id = st.style;
	st.anim = !strcmp(id, "neon") ? AN_NEON
		  : !strcmp(id, "capsulas") ? AN_POP
		  : !strcmp(id, "rafaga") ? AN_FADE
		  : !strcmp(id, "visor") ? AN_NONE
		  : !strcmp(id, "columna") ? AN_RISE
		  : !strcmp(id, "terminal") ? AN_TYPE
		  : !strcmp(id, "holo") ? AN_HOLO
		  : !strcmp(id, "vanguardia") ? AN_SWEEP
		  : !strcmp(id, "escuadra") ? AN_FLASH
					     : AN_SLIDE;
	if (st.anim == AN_SLIDE && !strcmp(st.background, "interferencia"))
		st.anim = AN_GLITCH;
	st.gap = 6 * k / 17;
	if (!strcmp(id, "rafaga"))
		st.gap = 2 * k / 17;
	else if (!strcmp(id, "visor"))
		st.gap = 8 * k / 17;
	st.fade_top = 48 * k / 17;
	const bool teletipo = !strcmp(id, "teletipo");
	bool horizontal = layout == LAYOUT_HORIZONTAL || (layout == LAYOUT_STYLE && teletipo);
	if (horizontal) {
		/* cinta de 1920 de ancho: los mensajes pasan de derecha a izquierda */
		st.width = 1920;
		st.height = teletipo ? 52 * k / 17 : 84 * k / 17;
		st.ticker = true;
		st.card_w = 4000; /* una sola linea */
	} else if (!strcmp(id, "columna") || teletipo) { /* lienzo vertical 1080x1920 */
		st.width = 1080;
		st.height = 1920;
		st.margin = 40;
		st.gap = 12 * k / 17;
		st.card_w = st.width - 2 * st.margin;
	} else {
		/* el ancho crece con la letra para que quepa lo mismo */
		st.width = k > 17 ? 560 * k / 17 : 560;
		st.height = k > 17 ? 900 * k / 17 : 900;
		st.card_w = st.width;
	}
	if (viewers) {
		/* barra de espectadores arriba (como la dibuja tc_raster_viewers) + aire */
		st.hdr = (int)ceil(k * 2.2) + 2 + 8 * k / 17;
		if (st.ticker) /* la cinta crece hacia arriba para que quepa */
			st.height += st.hdr;
	}
	return st;
}

/* Con g_sources_mtx cogido */
static void apply_style(struct tc_chat_source *s)
{
	struct tc_style st = build_style(&g_cfg, s->font_over, s->layout, s->viewers);
	pthread_mutex_lock(&s->mtx);
	bool changed = memcmp(&st, &s->st, sizeof(st)) != 0;
	s->st = st;
	if (changed)
		s->restyle = true;
	pthread_mutex_unlock(&s->mtx);
	if (changed)
		os_event_signal(s->wake);
}

void tc_chat_sources_set_style(const struct tc_config *c)
{
	pthread_mutex_lock(&g_sources_mtx);
	g_cfg = *c;
	g_cfg_set = true;
	for (size_t i = 0; i < g_sources.num; i++)
		apply_style(g_sources.array[i]);
	pthread_mutex_unlock(&g_sources_mtx);
}

tc_chat_source *tc_chat_source_from_obs(obs_source_t *src)
{
	return src ? (tc_chat_source *)obs_obj_get_data(src) : NULL;
}

static const char *cs_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "TotalChatron · Chat";
}

static void read_settings(struct tc_chat_source *s, obs_data_t *settings)
{
	int f = (int)obs_data_get_int(settings, "tamano");
	s->font_over = f <= 0 ? 0 : f < 10 ? 10 : f > 96 ? 96 : f;
	int l = (int)obs_data_get_int(settings, "disposicion");
	s->layout = l < 0 || l > 2 ? LAYOUT_STYLE : l;
	s->viewers = obs_data_get_bool(settings, "espectadores");
}

static void *cs_create(obs_data_t *settings, obs_source_t *src)
{
	struct tc_chat_source *s = bzalloc(sizeof(*s));
	s->src = src;
	read_settings(s, settings);
	pthread_mutex_lock(&g_sources_mtx);
	if (g_cfg_set)
		s->st = build_style(&g_cfg, s->font_over, s->layout, s->viewers);
	else
		s->st = default_style;
	pthread_mutex_unlock(&g_sources_mtx);
	pthread_mutex_init(&s->mtx, NULL);
	os_event_init(&s->wake, OS_EVENT_TYPE_AUTO);
	s->worker_ok = pthread_create(&s->worker, NULL, worker_loop, s) == 0;
	pthread_mutex_lock(&g_sources_mtx);
	da_push_back(g_sources, &s);
	pthread_mutex_unlock(&g_sources_mtx);
	return s;
}

static void cs_update(void *data, obs_data_t *settings)
{
	struct tc_chat_source *s = data;
	pthread_mutex_lock(&g_sources_mtx);
	read_settings(s, settings);
	if (g_cfg_set)
		apply_style(s);
	pthread_mutex_unlock(&g_sources_mtx);
}

static void cs_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "tamano", 0);
	obs_data_set_default_int(settings, "disposicion", LAYOUT_STYLE);
	obs_data_set_default_bool(settings, "espectadores", false);
}

static obs_properties_t *cs_properties(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p = obs_properties_add_int_slider(props, "tamano", obs_module_text("Fuente.Tamano"), 0, 96, 1);
	obs_property_int_set_suffix(p, " px");
	obs_property_set_long_description(p, obs_module_text("Fuente.TamanoAyuda"));
	p = obs_properties_add_list(props, "disposicion", obs_module_text("Fuente.Disposicion"), OBS_COMBO_TYPE_LIST,
				    OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, obs_module_text("Fuente.DispEstilo"), LAYOUT_STYLE);
	obs_property_list_add_int(p, obs_module_text("Fuente.DispVertical"), LAYOUT_VERTICAL);
	obs_property_list_add_int(p, obs_module_text("Fuente.DispHorizontal"), LAYOUT_HORIZONTAL);
	p = obs_properties_add_bool(props, "espectadores", obs_module_text("Fuente.Espectadores"));
	obs_property_set_long_description(p, obs_module_text("Fuente.EspectadoresAyuda"));
	obs_properties_add_text(props, "ayuda", obs_module_text("Fuente.PropAyuda"), OBS_TEXT_INFO);
	return props;
}

static void cs_destroy(void *data)
{
	struct tc_chat_source *s = data;
	pthread_mutex_lock(&g_sources_mtx);
	da_erase_item(g_sources, &s);
	pthread_mutex_unlock(&g_sources_mtx);
	os_atomic_set_long(&s->quit, 1);
	os_event_signal(s->wake);
	/* el hilo solo dibuja y descarga: termina en <250 ms + la descarga en curso */
	if (s->worker_ok)
		pthread_join(s->worker, NULL);
	while (s->head) {
		struct pending_msg *n = s->head->next;
		pending_free(s->head);
		s->head = n;
	}
	bfree(s->hdr_rgba);
	obs_enter_graphics();
	if (s->hdr_tex)
		gs_texture_destroy(s->hdr_tex);
	for (size_t i = 0; i < s->ready.num; i++)
		card_free(s->ready.array[i]);
	for (size_t i = 0; i < s->shown.num; i++)
		card_free(s->shown.array[i]);
	for (size_t i = 0; i < s->emotes.num; i++) {
		tc_img_free(s->emotes.array[i].img);
		bfree(s->emotes.array[i].path);
	}
	obs_leave_graphics();
	da_free(s->ready);
	da_free(s->shown);
	da_free(s->emotes);
	for (int i = 0; i < s->n_recent; i++)
		pending_free(s->recent[i]);
	strv_free(s->del_ids.array, s->del_ids.num);
	strv_free(s->del_users.array, s->del_users.num);
	da_free(s->del_ids);
	da_free(s->del_users);
	os_event_destroy(s->wake);
	pthread_mutex_destroy(&s->mtx);
	bfree(s);
}

static uint32_t cs_width(void *data)
{
	struct tc_chat_source *s = data;
	pthread_mutex_lock(&s->mtx);
	uint32_t w = (uint32_t)s->st.width;
	pthread_mutex_unlock(&s->mtx);
	return w;
}

static uint32_t cs_height(void *data)
{
	struct tc_chat_source *s = data;
	pthread_mutex_lock(&s->mtx);
	uint32_t h = (uint32_t)s->st.height;
	pthread_mutex_unlock(&s->mtx);
	return h;
}

static void cs_tick(void *data, float seconds)
{
	struct tc_chat_source *s = data;
	s->clock += seconds;
	uint64_t ns = (uint64_t)(seconds * 1e9);
	for (size_t i = 0; i < s->emotes.num; i++)
		if (s->emotes.array[i].ready)
			tc_img_tick(s->emotes.array[i].img, ns);
}

static float clamp01(float t)
{
	return t < 0 ? 0 : t > 1 ? 1 : t;
}

static float ease_out_cubic(float t)
{
	float u = 1 - clamp01(t);
	return 1 - u * u * u;
}

static float ease_out_quart(float t)
{
	float u = 1 - clamp01(t);
	return 1 - u * u * u * u;
}

static float ease_out_back(float t) /* rebote de Capsulas */
{
	t = clamp01(t);
	const float c1 = 1.56f, c3 = c1 + 1;
	float u = t - 1;
	return 1 + c3 * u * u * u + c1 * u * u;
}

/* Textura (o un trozo de ella: sx,sy,sw,sh en pixeles; sw = 0 = entera)
 * dibujada en x,y con tamano w,h y transparencia */
static void draw_tex_part(gs_texture_t *tex, float x, float y, float w, float h, float alpha, bool premult, uint32_t sx,
			  uint32_t sy, uint32_t sw, uint32_t sh)
{
	if (!tex)
		return;
	const uint32_t tw = gs_texture_get_width(tex), th = gs_texture_get_height(tex);
	const bool part = sw && sh && (sx || sy || sw != tw || sh != th);
	gs_effect_t *eff = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_eparam_t *img = gs_effect_get_param_by_name(eff, "image");
	gs_eparam_t *mul = gs_effect_get_param_by_name(eff, "multiplier");
	gs_effect_set_texture(img, tex);
	gs_effect_set_float(mul, alpha);
	gs_blend_state_push();
	if (premult)
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	else
		gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	gs_matrix_push();
	gs_matrix_translate3f(x, y, 0);
	if (part && (w != (float)sw || h != (float)sh))
		gs_matrix_scale3f(w / (float)sw, h / (float)sh, 1);
	while (gs_effect_loop(eff, "DrawMultiply")) {
		if (part)
			gs_draw_sprite_subregion(tex, 0, sx, sy, sw, sh);
		else
			gs_draw_sprite(tex, 0, (uint32_t)w, (uint32_t)h);
	}
	gs_matrix_pop();
	gs_blend_state_pop();
}

/* Rectangulo de color liso (destellos, barras, franja del Teletipo) */
static void draw_rect(float x, float y, float w, float h, uint32_t argb, float alpha)
{
	if (w <= 0 || h <= 0)
		return;
	gs_effect_t *eff = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_eparam_t *col = gs_effect_get_param_by_name(eff, "color");
	struct vec4 c;
	vec4_from_rgba(&c, ((argb >> 16) & 0xff) | (argb & 0xff00) | ((argb & 0xff) << 16) |
				   ((uint32_t)(((argb >> 24) & 0xff) * clamp01(alpha)) << 24));
	gs_effect_set_vec4(col, &c);
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA);
	gs_matrix_push();
	gs_matrix_translate3f(x, y, 0);
	while (gs_effect_loop(eff, "Solid"))
		gs_draw_sprite(NULL, 0, (uint32_t)w, (uint32_t)h);
	gs_matrix_pop();
	gs_blend_state_pop();
}

static struct emote_tex *find_emote(struct tc_chat_source *s, const char *path)
{
	for (size_t i = 0; i < s->emotes.num; i++)
		if (!strcmp(s->emotes.array[i].path, path))
			return &s->emotes.array[i];
	return NULL;
}

/* Como va cada tarjeta en este momento de su entrada */
struct pose {
	float dx, dy, alpha, scale; /* desplazamiento, transparencia, escala */
	float show_w, show_h;       /* parte visible (0-1) */
	float flash;                /* destello blanco encima (0-1) */
	float bar_x0, bar_x1;       /* barra roja de Vanguardia (0-1, -1 = no) */
	float line_y;               /* linea brillante de Holograma (0-1, -1 = no) */
};

static struct pose pose_for(const struct tc_style *st, const struct card *c, double age)
{
	struct pose p = {0, 0, 1, 1, 1, 1, 0, -1, -1, -1};
	const float t = (float)age;
	switch (st->anim) {
	case AN_SLIDE:
		p.alpha = ease_out_cubic(t / 0.22f);
		p.dx = -24.f * (1 - p.alpha);
		break;
	case AN_NEON: /* el encendido del halo: fundido algo mas lento */
		p.alpha = ease_out_cubic(t / 0.4f);
		break;
	case AN_POP:
		p.alpha = clamp01(t / 0.12f);
		p.scale = 0.85f + 0.15f * ease_out_back(t / 0.26f);
		break;
	case AN_FADE:
		p.alpha = clamp01(t / 0.15f);
		break;
	case AN_NONE:
		break;
	case AN_RISE:
		p.alpha = clamp01(t / 0.26f);
		p.dy = 24.f * (1 - ease_out_cubic(t / 0.26f));
		break;
	case AN_TYPE: {
		float dur = c->chars * 0.018f;
		dur = dur < 0.15f ? 0.15f : dur > 0.6f ? 0.6f : dur;
		/* por saltos de letra, como un teclado */
		float steps = (float)(c->chars > 0 ? c->chars : 20);
		p.show_w = (float)((int)(clamp01(t / dur) * steps)) / steps;
		if (p.show_w < 0.04f)
			p.show_w = 0.04f;
		break;
	}
	case AN_HOLO: {
		float e = ease_out_cubic(t / 0.5f);
		p.show_h = e;
		p.line_y = t < 0.5f ? e : -1;
		break;
	}
	case AN_SWEEP: {
		float e = ease_out_quart(t / 0.28f);
		p.show_w = e;
		if (t < 0.28f) { /* barra que cubre y luego se recoge por la derecha */
			float k = t / 0.28f;
			p.bar_x0 = k < 0.6f ? 0 : (k - 0.6f) / 0.4f;
			p.bar_x1 = e;
		}
		break;
	}
	case AN_FLASH:
		p.alpha = clamp01(t / 0.18f);
		p.dx = -14.f * (1 - p.alpha);
		p.flash = t < 0.3f ? 0.7f * (1 - t / 0.3f) : 0;
		break;
	case AN_GLITCH: {
		if (t < 0.32f) {
			int step = (int)(t / 0.064f);
			static const float jx[5] = {-8, 6, -3, 2, 0};
			static const float vis[5] = {0.35f, 0.4f, 0.3f, 0.4f, 1};
			p.alpha = step == 0 ? 0.6f : 1;
			p.dx = jx[step > 4 ? 4 : step];
			p.show_h = vis[step > 4 ? 4 : step];
		}
		break;
	}
	}
	return p;
}

/* Dibuja una tarjeta con su pose y sus emotes encima */
static void draw_card(struct tc_chat_source *s, struct card *c, float x, float y, struct pose *p, float fade)
{
	const float w = (float)c->w, h = (float)c->h;
	const float alpha = p->alpha * fade;
	if (alpha <= 0.01f)
		return;
	gs_matrix_push();
	if (p->scale != 1) { /* escalar desde la esquina de abajo a la izquierda */
		gs_matrix_translate3f(x, y + h, 0);
		gs_matrix_scale3f(p->scale, p->scale, 1);
		gs_matrix_translate3f(-x, -(y + h), 0);
	}
	uint32_t sw = (uint32_t)(w * clamp01(p->show_w)), sh = (uint32_t)(h * clamp01(p->show_h));
	if (sw < 1 || sh < 1) {
		gs_matrix_pop();
		return;
	}
	draw_tex_part(c->tex, x + p->dx, y + p->dy, (float)sw, (float)sh, alpha, true, 0, 0, sw, sh);
	for (int k = 0; k < c->num_emotes; k++) {
		struct emote_ref *e = &c->emotes[k];
		struct emote_tex *et = e->path ? find_emote(s, e->path) : NULL;
		if (!et || !et->ready || e->w <= 0)
			continue;
		if (e->x + e->w * 0.5f > (float)sw || e->y + e->h * 0.5f > (float)sh)
			continue; /* aun sin destapar */
		const struct tc_img_head *im = tc_img_head(et->img);
		/* respetar la proporcion del emote */
		float ar = im->cx && im->cy ? (float)im->cx / (float)im->cy : 1.f;
		float dw = ar >= 1 ? e->w : e->h * ar, dh = ar >= 1 ? e->w / ar : e->h;
		draw_tex_part(im->texture, x + p->dx + e->x + (e->w - dw) / 2, y + p->dy + e->y + (e->h - dh) / 2, dw, dh, alpha,
			      false, 0, 0, 0, 0);
	}
	if (p->flash > 0)
		draw_rect(x + p->dx, y + p->dy, (float)sw, (float)sh, 0xFFFFFFFF, p->flash * fade);
	if (p->bar_x0 >= 0 && p->bar_x1 > p->bar_x0)
		draw_rect(x + p->dx + w * p->bar_x0, y + p->dy, w * (p->bar_x1 - p->bar_x0), h, 0xFFCF4655, fade);
	if (p->line_y >= 0) {
		float ly = y + p->dy + h * p->line_y;
		draw_rect(x + p->dx, ly - 4, w, 8, 0xFF8CBFFF, 0.35f * fade);
		draw_rect(x + p->dx, ly - 1, w, 2, 0xFFCFE6FF, fade);
	}
	gs_matrix_pop();
}

static void cs_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);
	struct tc_chat_source *s = data;
	struct tc_style stc;
	const struct tc_style *st = &stc;

	/* 1. recoger tarjetas nuevas y borrados */
	DARRAY(struct card *) fresh = {0};
	DARRAY(char *) dids = {0};
	DARRAY(char *) dusers = {0};
	bool clear;
	uint8_t *hdr_rgba = NULL;
	int hdr_w = 0, hdr_h = 0;
	bool hdr_clear = false;
	pthread_mutex_lock(&s->mtx);
	stc = s->st;
	if (s->hdr_new) {
		hdr_rgba = s->hdr_rgba;
		s->hdr_rgba = NULL;
		hdr_w = s->hdr_w;
		hdr_h = s->hdr_h;
		s->hdr_new = false;
	}
	hdr_clear = s->hdr_clear;
	s->hdr_clear = false;
	da_move(fresh, s->ready);
	da_move(dids, s->del_ids);
	da_move(dusers, s->del_users);
	clear = s->clear_all;
	s->clear_all = false;
	pthread_mutex_unlock(&s->mtx);

	if ((hdr_clear || hdr_rgba) && s->hdr_tex) {
		gs_texture_destroy(s->hdr_tex);
		s->hdr_tex = NULL;
	}
	if (hdr_rgba) {
		const uint8_t *planes[1] = {hdr_rgba};
		s->hdr_tex = gs_texture_create((uint32_t)hdr_w, (uint32_t)hdr_h, GS_RGBA, 1, planes, 0);
		s->hdr_tex_w = hdr_w;
		s->hdr_tex_h = hdr_h;
		bfree(hdr_rgba);
	}
	/* barra de espectadores: arriba y centrada (si cabe; si no, se encoge) */
	if (s->hdr_tex && st->hdr > 0) {
		float bw = (float)s->hdr_tex_w, bh = (float)s->hdr_tex_h;
		const float maxw = (float)st->width - 2.f * (float)st->margin;
		const float sc = bw > maxw && maxw > 0 ? maxw / bw : 1.f;
		draw_tex_part(s->hdr_tex, ((float)st->width - bw * sc) / 2.f, (float)st->margin, bw * sc, bh * sc, 1.f, true, 0, 0,
			      (uint32_t)bw, (uint32_t)bh);
	}

	if (clear) /* antes de poner las nuevas (al cambiar el estilo llegan juntas) */
		for (size_t i = 0; i < s->shown.num; i++)
			s->shown.array[i]->gone = true;
	for (size_t i = 0; i < fresh.num; i++) {
		struct card *c = fresh.array[i];
		const uint8_t *planes[1] = {c->rgba};
		c->tex = gs_texture_create((uint32_t)c->w, (uint32_t)c->h, GS_RGBA, 1, planes, 0);
		if (!c->tex)
			blog(LOG_WARNING, "[TotalChatron] no se pudo crear la textura %dx%d", c->w, c->h);
		bfree(c->rgba); /* ya esta en la GPU */
		c->rgba = NULL;
		c->born = -1; /* empieza a contar cuando se ve */
		for (int k = 0; k < c->num_emotes; k++) {
			const char *path = c->emotes[k].path;
			if (!path || find_emote(s, path))
				continue;
			struct emote_tex *et = da_push_back_new(s->emotes);
			et->path = bstrdup(path);
			et->img = tc_img_load(path);
			et->ready = et->img != NULL;
		}
		da_push_back(s->shown, &c);
	}
	da_free(fresh);
	for (size_t i = 0; i < s->shown.num; i++) {
		struct card *c = s->shown.array[i];
		for (size_t k = 0; k < dids.num; k++)
			if (!strcmp(c->id, dids.array[k]))
				c->gone = true;
		for (size_t k = 0; k < dusers.num; k++)
			if (!strcmp(c->user_id, dusers.array[k]))
				c->gone = true;
	}
	strv_free(dids.array, dids.num);
	strv_free(dusers.array, dusers.num);
	da_free(dids);
	da_free(dusers);

	/* 2. quitar lo borrado y lo que sobra */
	for (size_t i = 0; i < s->shown.num;) {
		if (s->shown.array[i]->gone || !s->shown.array[i]->tex) {
			card_free(s->shown.array[i]);
			da_erase(s->shown, i);
		} else {
			i++;
		}
	}
	const int keep = st->ticker ? 60 : st->max_msgs + 2;
	while ((int)s->shown.num > keep) {
		card_free(s->shown.array[0]);
		da_erase(s->shown, 0);
	}

	for (size_t i = 0; i < s->emotes.num; i++)
		if (s->emotes.array[i].ready)
			tc_img_update_texture(s->emotes.array[i].img);
	if (getenv("TOTALCHATRON_DEBUG")) {
		static uint64_t last;
		if (os_gettime_ns() - last > 1000000000ULL) {
			last = os_gettime_ns();
			blog(LOG_INFO, "[TotalChatron] debug: %d tarjetas, reloj %.2f", (int)s->shown.num, s->clock);
		}
	}

	/* 3a. Teletipo: franja abajo y mensajes que pasan de derecha a izquierda */
	if (st->ticker) {
		/* Teletipo trae su franja; con otro estilo, cada mensaje con su fondo */
		const bool band_on = !strcmp(st->style, "teletipo");
		const float H = (float)st->height, W = (float)st->width;
		const float band = band_on ? 48.f * st->font_px / 17.f : H - (float)st->hdr;
		if (band_on) {
			draw_rect(0, H - band, W, band, 0xD10A0D12, 1);
			draw_rect(0, H - band - 2, W * 0.5f, 2, 0xFFCF4655, 1);
			draw_rect(W * 0.5f, H - band - 2, W * 0.5f, 2, 0xFF3E8FD6, 1);
		}
		float speed = 90.f * st->font_px / 17.f;
		const float sep = (band_on ? 29.f : 22.f) * st->font_px / 17.f;
		float tail = 0; /* donde acaba el ultimo mensaje */
		for (size_t i = 0; i < s->shown.num; i++) {
			struct card *c = s->shown.array[i];
			if (c->x < 0 && c->born < 0) { /* entra por la derecha, detras del anterior */
				c->x = tail > W ? tail : W;
				c->born = s->clock;
			}
			float sc = (float)c->h > band - 4 ? (band - 4) / (float)c->h : 1.f;
			tail = c->x + (float)c->w * sc + sep;
		}
		/* chat rapido: la cinta acelera para no quedarse atrasada (hasta x4) */
		if (tail > W * 1.5f)
			speed *= 1.f + fminf(3.f, (tail - W * 1.5f) / W);
		const float dt = s->shown.num ? 1.f / 60.f : 0; /* se mueve con el reloj */
		float step = s->ticker_clock <= 0 ? dt : (float)(s->clock - s->ticker_clock);
		if (step < 0 || step > 0.25f)
			step = dt;
		s->ticker_clock = s->clock;
		for (size_t i = 0; i < s->shown.num;) {
			struct card *c = s->shown.array[i];
			c->x -= speed * step;
			if (c->x + (float)c->w + sep < 0) {
				card_free(c);
				da_erase(s->shown, i);
				continue;
			}
			struct pose p = {0, 0, 1, 1, 1, 1, 0, -1, -1, -1};
			/* si un estilo hace la tarjeta mas alta que la cinta, se encoge */
			if ((float)c->h > band - 4)
				p.scale = (band - 4) / (float)c->h;
			float y = H - band + (band - (float)c->h * p.scale) / 2 - (float)c->h * (1 - p.scale);
			draw_card(s, c, c->x, y, &p, 1);
			if (!band_on) {
				i++;
				continue;
			}
			/* rombo rojo/azul entre mensajes */
			float rx = c->x + (float)c->w + sep / 2, ry = H - band / 2, d = 6.5f * st->font_px / 17.f;
			gs_matrix_push();
			gs_matrix_translate3f(rx, ry, 0);
			gs_matrix_rotaa4f(0, 0, 1, RAD(45));
			draw_rect(-d / 2, -d / 2, d / 2, d, 0xFFCF4655, 1);
			draw_rect(0, -d / 2, d / 2, d, 0xFF3E8FD6, 1);
			gs_matrix_pop();
			i++;
		}
		return;
	}

	/* 3b. columna: de abajo arriba, con fundido arriba */
	float bottom = (float)(st->height - st->margin);
	for (int i = (int)s->shown.num - 1; i >= 0; i--) {
		struct card *c = s->shown.array[i];
		float h = (float)c->h;
		float target = bottom - h;
		if (c->y < 0) /* sube suave hasta su sitio */
			c->y = target;
		else
			c->y += (target - c->y) * 0.25f;
		bottom = target - (float)st->gap;
		if (c->born < 0) /* redibujada por cambio de estilo: ya entrada */
			c->born = c->instant ? s->clock - 60 : s->clock;
		struct pose p = pose_for(st, c, s->clock - c->born);
		float fade = 1;
		const float top0 = (float)(st->margin + st->hdr); /* debajo de la barra de espectadores */
		const float top = top0 + (float)st->fade_top;
		if (c->y < top)
			fade = c->y <= top0 ? 0.f : (c->y - top0) / (float)st->fade_top;
		if (fade <= 0.01f)
			continue;
		draw_card(s, c, (float)st->margin, c->y, &p, fade);
	}
}

void tc_chat_source_register(void)
{
	/* letras propias del plugin (OFL) */
	const struct tc_qt_fns *qt = tc_qt();
	char *dir = obs_module_file("fonts");
	if (dir && qt->load_fonts) {
		char *abs = os_get_abs_path_ptr(dir);
		int n = qt->load_fonts(TC_RASTER_ABI, abs ? abs : dir);
		blog(LOG_INFO, "[TotalChatron] %d letras propias cargadas", n);
		bfree(abs);
	}
	bfree(dir);
	struct obs_source_info si = {0};
	si.id = "totalchatron_chat";
	si.type = OBS_SOURCE_TYPE_INPUT;
	si.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
	si.get_name = cs_name;
	si.create = cs_create;
	si.destroy = cs_destroy;
	si.get_width = cs_width;
	si.get_height = cs_height;
	si.video_tick = cs_tick;
	si.video_render = cs_render;
	si.update = cs_update;
	si.get_defaults = cs_defaults;
	si.get_properties = cs_properties;
	si.icon_type = OBS_ICON_TYPE_TEXT;
	obs_register_source(&si);
}
