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
#include <graphics/image-file.h>
#include <util/platform.h>
#include <util/threading.h>
#include <util/darray.h>
#include <util/dstr.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "chat.h"
#include "http.h"
#include "chat-source.h"
#include "qtbridge.h"
#include "config.h"

/* ------------------------------------------------------------ estilo */

struct tc_style {
	int width, height, font_px, gap, max_msgs, pad_x, pad_y, radius;
	uint32_t bg, text;
	int fade_top;
	float enter_s;
	char style[32], background[32];
};

static const struct tc_style default_style = {
	.width = 560, .height = 900, .font_px = 17, .gap = 6, .max_msgs = 9,
	.pad_x = 11, .pad_y = 7, .radius = 6,
	.bg = 0xE011161D, .text = 0xFFE6EBF0,
	.fade_top = 48, .enter_s = 0.22f,
	.style = "tactico", .background = "placa",
};

/* ajustes actuales de la fuente (los pone el panel) */
static struct tc_style g_style;
static bool g_style_set;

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
	bool gone;
};

struct emote_tex {
	char *path;
	gs_image_file_t img;
	bool ready;
};

struct tc_chat_source {
	obs_source_t *src;
	struct tc_style st;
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
		.id = st.style, .background = st.background, .width = st.width, .font_px = st.font_px,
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
	struct tc_raster_in in = {
		.platform = m->platform, .kind = m->kind, .flags = m->flags,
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
	qt->raster_free(&out);
	return c;
}

static void *worker_loop(void *arg)
{
	struct tc_chat_source *s = arg;
	os_set_thread_name("totalchatron-raster");
	bool warned = false;
	while (!os_atomic_load_long(&s->quit)) {
		pthread_mutex_lock(&s->mtx);
		struct pending_msg *m = s->head;
		if (m) {
			s->head = m->next;
			if (!s->head)
				s->tail = NULL;
			s->n_pending--;
		}
		pthread_mutex_unlock(&s->mtx);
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
		pending_free(m);
		pthread_mutex_lock(&s->mtx);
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

void tc_chat_sources_set_style(const struct tc_config *c)
{
	struct tc_style st = default_style;
	st.font_px = c->font_px;
	st.max_msgs = c->max_msgs;
	/* la separacion y los margenes crecen con la letra */
	st.gap = st.gap * c->font_px / 17;
	st.pad_x = st.pad_x * c->font_px / 17;
	st.pad_y = st.pad_y * c->font_px / 17;
	snprintf(st.style, sizeof(st.style), "%s", c->style);
	snprintf(st.background, sizeof(st.background), "%s", c->background);
	pthread_mutex_lock(&g_sources_mtx);
	g_style = st;
	g_style_set = true;
	for (size_t i = 0; i < g_sources.num; i++) {
		struct tc_chat_source *s = g_sources.array[i];
		pthread_mutex_lock(&s->mtx);
		s->st = st;
		pthread_mutex_unlock(&s->mtx);
	}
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

static void *cs_create(obs_data_t *settings, obs_source_t *src)
{
	UNUSED_PARAMETER(settings);
	struct tc_chat_source *s = bzalloc(sizeof(*s));
	s->src = src;
	pthread_mutex_lock(&g_sources_mtx);
	s->st = g_style_set ? g_style : default_style;
	pthread_mutex_unlock(&g_sources_mtx);
	pthread_mutex_init(&s->mtx, NULL);
	os_event_init(&s->wake, OS_EVENT_TYPE_AUTO);
	s->worker_ok = pthread_create(&s->worker, NULL, worker_loop, s) == 0;
	pthread_mutex_lock(&g_sources_mtx);
	da_push_back(g_sources, &s);
	pthread_mutex_unlock(&g_sources_mtx);
	return s;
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
	obs_enter_graphics();
	for (size_t i = 0; i < s->ready.num; i++)
		card_free(s->ready.array[i]);
	for (size_t i = 0; i < s->shown.num; i++)
		card_free(s->shown.array[i]);
	for (size_t i = 0; i < s->emotes.num; i++) {
		gs_image_file_free(&s->emotes.array[i].img);
		bfree(s->emotes.array[i].path);
	}
	obs_leave_graphics();
	da_free(s->ready);
	da_free(s->shown);
	da_free(s->emotes);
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
	return (uint32_t)((struct tc_chat_source *)data)->st.width;
}

static uint32_t cs_height(void *data)
{
	return (uint32_t)((struct tc_chat_source *)data)->st.height;
}

static void cs_tick(void *data, float seconds)
{
	struct tc_chat_source *s = data;
	s->clock += seconds;
	uint64_t ns = (uint64_t)(seconds * 1e9);
	for (size_t i = 0; i < s->emotes.num; i++)
		if (s->emotes.array[i].ready && s->emotes.array[i].img.is_animated_gif)
			gs_image_file_tick(&s->emotes.array[i].img, ns);
}

static float ease_out_cubic(float t)
{
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	float u = 1 - t;
	return 1 - u * u * u;
}

static void draw_tex(gs_texture_t *tex, float x, float y, float w, float h, float alpha, bool premult)
{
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
	while (gs_effect_loop(eff, "DrawMultiply"))
		gs_draw_sprite(tex, 0, (uint32_t)w, (uint32_t)h);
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
	pthread_mutex_lock(&s->mtx);
	stc = s->st;
	da_move(fresh, s->ready);
	da_move(dids, s->del_ids);
	da_move(dusers, s->del_users);
	clear = s->clear_all;
	s->clear_all = false;
	pthread_mutex_unlock(&s->mtx);

	for (size_t i = 0; i < fresh.num; i++) {
		struct card *c = fresh.array[i];
		const uint8_t *planes[1] = {c->rgba};
		c->tex = gs_texture_create((uint32_t)c->w, (uint32_t)c->h, GS_RGBA, 1, planes, 0);
		if (!c->tex)
			blog(LOG_WARNING, "[TotalChatron] no se pudo crear la textura %dx%d", c->w, c->h);
		bfree(c->rgba); /* ya esta en la GPU */
		c->rgba = NULL;
		c->born = s->clock;
		for (int k = 0; k < c->num_emotes; k++) {
			const char *path = c->emotes[k].path;
			if (!path || find_emote(s, path))
				continue;
			struct emote_tex *et = da_push_back_new(s->emotes);
			et->path = bstrdup(path);
			gs_image_file_init(&et->img, path);
			gs_image_file_init_texture(&et->img);
			et->ready = et->img.texture != NULL;
		}
		da_push_back(s->shown, &c);
	}
	da_free(fresh);
	for (size_t i = 0; i < s->shown.num; i++) {
		struct card *c = s->shown.array[i];
		if (clear)
			c->gone = true;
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
		if (s->shown.array[i]->gone) {
			card_free(s->shown.array[i]);
			da_erase(s->shown, i);
		} else {
			i++;
		}
	}
	while ((int)s->shown.num > st->max_msgs + 2) {
		card_free(s->shown.array[0]);
		da_erase(s->shown, 0);
	}

	/* 3. colocar de abajo arriba y dibujar */
	for (size_t i = 0; i < s->emotes.num; i++)
		if (s->emotes.array[i].ready && s->emotes.array[i].img.is_animated_gif)
			gs_image_file_update_texture(&s->emotes.array[i].img);
	if (getenv("TOTALCHATRON_DEBUG")) {
		static uint64_t last;
		if (os_gettime_ns() - last > 1000000000ULL) {
			last = os_gettime_ns();
			blog(LOG_INFO, "[TotalChatron] debug: %d tarjetas, reloj %.2f", (int)s->shown.num, s->clock);
		}
	}
	float bottom = (float)st->height;
	for (int i = (int)s->shown.num - 1; i >= 0; i--) {
		struct card *c = s->shown.array[i];
		if (!c->tex)
			continue;
		float h = (float)c->h, w = (float)c->w;
		float target = bottom - h;
		if (c->y < 0) /* sube suave hasta su sitio */
			c->y = target;
		else
			c->y += (target - c->y) * 0.25f;
		bottom = target - (float)st->gap;
		float t = (float)((s->clock - c->born) / st->enter_s);
		float slide = (1 - ease_out_cubic(t)) * -40.f;
		float alpha = ease_out_cubic(t);
		if (c->y < st->fade_top)
			alpha *= c->y <= 0 ? 0.f : c->y / (float)st->fade_top;
		if (alpha <= 0.01f)
			continue;
		draw_tex(c->tex, slide, c->y, w, h, alpha, true);
		for (int k = 0; k < c->num_emotes; k++) {
			struct emote_ref *e = &c->emotes[k];
			struct emote_tex *et = e->path ? find_emote(s, e->path) : NULL;
			if (!et || !et->ready)
				continue;
			gs_image_file_t *im = &et->img;
			/* respetar la proporcion del emote */
			float ar = im->cx && im->cy ? (float)im->cx / (float)im->cy : 1.f;
			float dw = ar >= 1 ? e->w : e->h * ar, dh = ar >= 1 ? e->w / ar : e->h;
			draw_tex(im->texture, slide + e->x + (e->w - dw) / 2, c->y + e->y + (e->h - dh) / 2, dw, dh,
				 alpha, false);
		}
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
	si.icon_type = OBS_ICON_TYPE_TEXT;
	obs_register_source(&si);
}
