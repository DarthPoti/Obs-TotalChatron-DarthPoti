/* TotalChatron by DarthPoti - fuentes «Encuesta» y «Espectadores»
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Dos fuentes pequenas para colocar donde se quiera en la escena:
 *  - totalchatron_poll: la encuesta multired abierta (barras con el color de
 *    cada red, porcentaje y tiempo). Aparece al abrirla y se va sola un rato
 *    despues de cerrarla.
 *  - totalchatron_viewers: el contador de espectadores de todas las redes.
 * Las dos se dibujan con la parte Qt (tc_raster_poll / tc_raster_viewers) con
 * el estilo elegido en la pestana Estilos, y solo se redibujan si algo cambia. */
#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/platform.h>
#include <util/bmem.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "extra-sources.h"
#include "config.h"
#include "hub.h"
#include "poll.h"
#include "qtbridge.h"

enum { K_POLL, K_VIEWERS };

struct extra {
	int kind;
	obs_source_t *src;
	/* propiedades */
	int width, font_over, hold_s;
	/* imagen pendiente de subir (la pinta el tick, la sube el render) */
	uint8_t *rgba;
	int img_w, img_h;
	bool img_new;
	gs_texture_t *tex;
	int tex_w, tex_h;
	/* estado */
	uint32_t rev;
	char timer[16];
	float frac[TC_POLL_MAX], target[TC_POLL_MAX];
	float alpha, alpha_target;
	float since_raster, since_check;
	bool dirty;
	char style_key[96];
	long long v_total, v_per[TC_PLATFORM_COUNT];
	struct tc_ui_poll poll;
};

static void style_for(struct extra *e, struct tc_raster_style *rs, struct tc_config *c)
{
	tc_config_get(c);
	memset(rs, 0, sizeof(*rs));
	rs->id = c->style;
	rs->background = c->background;
	rs->font_px = e->font_over > 0 ? e->font_over : c->font_px;
	rs->width = e->width;
	rs->pad_x = 11 * rs->font_px / 17;
	rs->pad_y = 7 * rs->font_px / 17;
	rs->radius = 6;
	rs->bg = 0xE011161D;
	rs->text = 0xFFE6EBF0;
	rs->font_body = "Inter";
	rs->font_label = "Oswald";
}

static void set_image(struct extra *e, struct tc_raster_out *out)
{
	const struct tc_qt_fns *qt = tc_qt();
	if (!out->rgba) {
		if (qt->raster_free)
			qt->raster_free(out);
		return;
	}
	uint8_t *copy = bmemdup(out->rgba, (size_t)out->stride * (size_t)out->height);
	bfree(e->rgba);
	e->rgba = copy;
	e->img_w = out->width;
	e->img_h = out->height;
	e->img_new = true;
	qt->raster_free(out);
}

/* ------------------------------------------------------------ encuesta */

static void poll_raster(struct extra *e)
{
	const struct tc_qt_fns *qt = tc_qt();
	if (!qt->raster_poll)
		return;
	struct tc_config c;
	struct tc_raster_style rs;
	style_for(e, &rs, &c);
	const struct tc_ui_poll *p = &e->poll;
	struct tc_raster_poll_in in;
	memset(&in, 0, sizeof(in));
	in.style = &rs;
	in.width = e->width;
	in.title = obs_module_text(p->state == TC_POLL_CLOSED ? "Encuesta.RotuloFin" : "Encuesta.Rotulo");
	in.question = p->question;
	in.num_options = p->num_options;
	int best = -1, best_n = 0, tie = 0;
	for (int i = 0; i < p->num_options; i++) {
		in.options[i] = p->options[i];
		in.frac[i] = e->frac[i];
		int ov = 0;
		for (int j = 0; j < TC_PLATFORM_COUNT; j++) {
			in.votes[i][j] = p->votes[i][j];
			ov += p->votes[i][j];
		}
		if (ov > best_n) {
			best = i;
			best_n = ov;
			tie = 0;
		} else if (ov == best_n && ov > 0) {
			tie = 1;
		}
	}
	in.total = p->total;
	in.winner = p->state == TC_POLL_CLOSED && !tie ? best : -1;
	char votes[64], how[200];
	snprintf(votes, sizeof(votes), obs_module_text(p->total == 1 ? "Encuesta.Voto" : "Encuesta.Votos"), p->total);
	in.votes_text = votes;
	if (p->state == TC_POLL_CLOSED) {
		snprintf(how, sizeof(how), "%s", obs_module_text("Encuesta.Cerrada"));
	} else {
		/* "Escribe 1, 2 o 3 en el chat" */
		char nums[40] = "";
		for (int i = 0; i < p->num_options; i++) {
			char t[24];
			snprintf(t, sizeof(t), "%s%d", i == 0 ? "" : i == p->num_options - 1 ? obs_module_text("Encuesta.O") : ", ",
				 (i + 1) % 10);
			strncat(nums, t, sizeof(nums) - strlen(nums) - 1);
		}
		snprintf(how, sizeof(how), obs_module_text("Encuesta.ComoVotar"), nums);
	}
	in.footer = how;
	in.timer = e->timer;
	struct tc_raster_out out = {0};
	if (qt->raster_poll(TC_RASTER_ABI, &in, &out))
		set_image(e, &out);
	else if (qt->raster_free)
		qt->raster_free(&out);
}

static void poll_tick(struct extra *e, float dt)
{
	e->since_check += dt;
	if (e->since_check >= 0.1f || e->dirty) {
		e->since_check = 0;
		struct tc_ui_poll p;
		tc_poll_get(&p);
		char timer[16] = "";
		if (p.state == TC_POLL_OPEN && p.seconds_left >= 0)
			snprintf(timer, sizeof(timer), "%d:%02d", p.seconds_left / 60, p.seconds_left % 60);
		bool visible = p.state == TC_POLL_OPEN ||
			       (p.state == TC_POLL_CLOSED &&
				(e->hold_s <= 0 || (int64_t)time(NULL) * 1000 - p.closed_ms < (int64_t)e->hold_s * 1000));
		e->alpha_target = visible ? 1.f : 0.f;
		if (p.rev != e->rev || strcmp(timer, e->timer)) {
			if (p.state != TC_POLL_NONE || e->poll.state == TC_POLL_NONE) {
				if (p.state != TC_POLL_NONE && e->poll.state == TC_POLL_NONE)
					memset(e->frac, 0, sizeof(e->frac)); /* las barras crecen desde cero */
				e->poll = p; /* sin encuesta: se queda la ultima mientras se desvanece */
			}
			e->rev = p.rev;
			snprintf(e->timer, sizeof(e->timer), "%s", timer);
			for (int i = 0; i < TC_POLL_MAX; i++) {
				int ov = 0;
				for (int j = 0; j < TC_PLATFORM_COUNT; j++)
					ov += p.votes[i][j];
				e->target[i] = p.total > 0 ? (float)ov / (float)p.total : 0.f;
			}
			e->dirty = true;
		}
	}
	/* aparecer / desaparecer */
	if (e->alpha != e->alpha_target) {
		float step = dt / 0.3f;
		e->alpha = e->alpha < e->alpha_target ? fminf(e->alpha_target, e->alpha + step)
						      : fmaxf(e->alpha_target, e->alpha - step);
	}
	/* barras que crecen poco a poco */
	bool moving = false;
	for (int i = 0; i < TC_POLL_MAX; i++) {
		float d = e->target[i] - e->frac[i];
		if (fabsf(d) > 0.002f) {
			e->frac[i] += d * fminf(1.f, dt * 7.f);
			moving = true;
		} else {
			e->frac[i] = e->target[i];
		}
	}
	e->since_raster += dt;
	if ((e->dirty || moving) && e->since_raster >= 1.f / 30.f && e->poll.num_options > 0) {
		e->since_raster = 0;
		e->dirty = false;
		poll_raster(e);
	}
}

/* ------------------------------------------------------------ espectadores */

static void viewers_tick(struct extra *e, float dt)
{
	e->since_check += dt;
	if (e->since_check < 1.f && !e->dirty)
		return;
	e->since_check = 0;
	const struct tc_qt_fns *qt = tc_qt();
	if (!qt->raster_viewers)
		return;
	struct tc_config c;
	struct tc_raster_style rs;
	style_for(e, &rs, &c);
	long long per[TC_PLATFORM_COUNT];
	long long total = tc_hub_viewers(per);
	char key[96];
	snprintf(key, sizeof(key), "%s|%s|%d", c.style, c.background, rs.font_px);
	if (!e->dirty && total == e->v_total && !memcmp(per, e->v_per, sizeof(per)) && !strcmp(key, e->style_key))
		return;
	e->dirty = false;
	e->v_total = total;
	memcpy(e->v_per, per, sizeof(per));
	snprintf(e->style_key, sizeof(e->style_key), "%s", key);
	struct tc_raster_viewers_in in = {
		.style = &rs, .label = obs_module_text("Fuente.EspectadoresRotulo"), .total = total,
		.thousands = obs_module_text("Fuente.Miles"),
	};
	bool any[TC_PLATFORM_COUNT] = {0};
	for (int i = 0; i < c.num_ch; i++)
		if (c.ch[i].enabled && c.ch[i].platform >= 0 && c.ch[i].platform < TC_PLATFORM_COUNT)
			any[c.ch[i].platform] = true;
	for (int i = 0; i < TC_PLATFORM_COUNT; i++)
		in.per[i] = per[i] >= 0 ? per[i] : any[i] ? -2 : -1;
	struct tc_raster_out out = {0};
	if (qt->raster_viewers(TC_RASTER_ABI, &in, &out))
		set_image(e, &out);
	else if (qt->raster_free)
		qt->raster_free(&out);
	e->alpha = e->alpha_target = 1.f;
}

/* ------------------------------------------------------------ comun */

static void ex_update(void *data, obs_data_t *s)
{
	struct extra *e = data;
	e->width = (int)obs_data_get_int(s, "ancho");
	if (e->width < 200)
		e->width = 200;
	e->font_over = (int)obs_data_get_int(s, "tamano");
	e->hold_s = (int)obs_data_get_int(s, "segundos_resultado");
	e->dirty = true;
	e->style_key[0] = 0;
}

static void *ex_create_kind(obs_data_t *s, obs_source_t *src, int kind)
{
	struct extra *e = bzalloc(sizeof(*e));
	e->kind = kind;
	e->src = src;
	e->rev = (uint32_t)-1;
	e->v_total = -9;
	ex_update(e, s);
	return e;
}

static void *poll_create(obs_data_t *s, obs_source_t *src)
{
	return ex_create_kind(s, src, K_POLL);
}

static void *viewers_create(obs_data_t *s, obs_source_t *src)
{
	return ex_create_kind(s, src, K_VIEWERS);
}

static void ex_destroy(void *data)
{
	struct extra *e = data;
	if (e->tex) {
		obs_enter_graphics();
		gs_texture_destroy(e->tex);
		obs_leave_graphics();
	}
	bfree(e->rgba);
	bfree(e);
}

static void ex_tick(void *data, float dt)
{
	struct extra *e = data;
	if (e->kind == K_POLL)
		poll_tick(e, dt);
	else
		viewers_tick(e, dt);
}

static void ex_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);
	struct extra *e = data;
	if (e->img_new) {
		e->img_new = false;
		if (e->tex && (e->tex_w != e->img_w || e->tex_h != e->img_h)) {
			gs_texture_destroy(e->tex);
			e->tex = NULL;
		}
		if (!e->tex) {
			const uint8_t *planes[1] = {e->rgba};
			e->tex = gs_texture_create((uint32_t)e->img_w, (uint32_t)e->img_h, GS_RGBA, 1, planes, GS_DYNAMIC);
			e->tex_w = e->img_w;
			e->tex_h = e->img_h;
		} else {
			gs_texture_set_image(e->tex, e->rgba, (uint32_t)e->img_w * 4, false);
		}
	}
	if (!e->tex || e->alpha <= 0.001f)
		return;
	gs_effect_t *eff = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_eparam_t *img = gs_effect_get_param_by_name(eff, "image");
	gs_eparam_t *mul = gs_effect_get_param_by_name(eff, "multiplier");
	gs_effect_set_texture(img, e->tex);
	gs_effect_set_float(mul, e->alpha);
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	/* aparece subiendo un poco */
	const float lift = (1.f - e->alpha) * 14.f;
	gs_matrix_push();
	gs_matrix_translate3f(0, lift, 0);
	while (gs_effect_loop(eff, "DrawMultiply"))
		gs_draw_sprite(e->tex, 0, (uint32_t)e->tex_w, (uint32_t)e->tex_h);
	gs_matrix_pop();
	gs_blend_state_pop();
}

static uint32_t ex_width(void *data)
{
	struct extra *e = data;
	return e->tex_w ? (uint32_t)e->tex_w : e->kind == K_POLL ? (uint32_t)e->width : 420;
}

static uint32_t ex_height(void *data)
{
	struct extra *e = data;
	return e->tex_h ? (uint32_t)e->tex_h : e->kind == K_POLL ? 260 : 40;
}

static const char *poll_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("Encuesta.Fuente");
}

static const char *viewers_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("Espectadores.Fuente");
}

static void poll_defaults(obs_data_t *s)
{
	obs_data_set_default_int(s, "ancho", 560);
	obs_data_set_default_int(s, "tamano", 0);
	obs_data_set_default_int(s, "segundos_resultado", 30);
}

static void viewers_defaults(obs_data_t *s)
{
	obs_data_set_default_int(s, "ancho", 560);
	obs_data_set_default_int(s, "tamano", 0);
}

static obs_properties_t *poll_props(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p = obs_properties_add_int_slider(props, "ancho", obs_module_text("Encuesta.Ancho"), 260, 1400, 10);
	obs_property_int_set_suffix(p, " px");
	p = obs_properties_add_int_slider(props, "tamano", obs_module_text("Fuente.Tamano"), 0, 96, 1);
	obs_property_int_set_suffix(p, " px");
	obs_property_set_long_description(p, obs_module_text("Fuente.TamanoAyuda"));
	p = obs_properties_add_int(props, "segundos_resultado", obs_module_text("Encuesta.Resultado"), 0, 3600, 5);
	obs_property_int_set_suffix(p, " s");
	obs_property_set_long_description(p, obs_module_text("Encuesta.ResultadoAyuda"));
	obs_properties_add_text(props, "ayuda", obs_module_text("Encuesta.PropAyuda"), OBS_TEXT_INFO);
	return props;
}

static obs_properties_t *viewers_props(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p = obs_properties_add_int_slider(props, "tamano", obs_module_text("Fuente.Tamano"), 0, 96, 1);
	obs_property_int_set_suffix(p, " px");
	obs_property_set_long_description(p, obs_module_text("Fuente.TamanoAyuda"));
	obs_properties_add_text(props, "ayuda", obs_module_text("Espectadores.PropAyuda"), OBS_TEXT_INFO);
	return props;
}

void tc_extra_sources_register(void)
{
	struct obs_source_info si = {0};
	si.type = OBS_SOURCE_TYPE_INPUT;
	si.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
	si.destroy = ex_destroy;
	si.get_width = ex_width;
	si.get_height = ex_height;
	si.video_tick = ex_tick;
	si.video_render = ex_render;
	si.update = ex_update;
	si.icon_type = OBS_ICON_TYPE_TEXT;

	si.id = "totalchatron_poll";
	si.get_name = poll_name;
	si.create = poll_create;
	si.get_defaults = poll_defaults;
	si.get_properties = poll_props;
	obs_register_source(&si);

	si.id = "totalchatron_viewers";
	si.get_name = viewers_name;
	si.create = viewers_create;
	si.get_defaults = viewers_defaults;
	si.get_properties = viewers_props;
	obs_register_source(&si);
}
