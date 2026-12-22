/* TotalChatron by DarthPoti - tabla de funciones del nucleo para el panel
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <stdio.h>
#include <string.h>
#include "ui-core.h"
#include "hub.h"
#include "poll.h"
#include "config.h"
#include "chat-source.h"
#include "version.h"

void (*tc_ui_open_guide)(void);
void (*tc_ui_check_updates)(void);
bool (*tc_ui_voice_at)(int i, char *name, size_t n);

static void set_config(const struct tc_config *in)
{
	tc_config_set(in);
	tc_hub_apply_config();
}

static bool emote_path(const char *url, char *out, size_t n)
{
	char *p = tc_emote_fetch(url);
	if (!p)
		return false;
	snprintf(out, n, "%s", p);
	bfree(p);
	return true;
}

static void open_guide(void)
{
	if (tc_ui_open_guide)
		tc_ui_open_guide();
}

static void check_updates(void)
{
	if (tc_ui_check_updates)
		tc_ui_check_updates();
}

static const char *footer(void)
{
	return "TotalChatron " TC_VERSION " by DarthPoti";
}

static bool count_cb(void *data, obs_source_t *src)
{
	if (!strcmp(obs_source_get_unversioned_id(src), "totalchatron_chat"))
		(*(int *)data)++;
	return true;
}

struct extra_count {
	const char *id;
	int n;
};

static bool count_extra_cb(void *data, obs_source_t *src)
{
	struct extra_count *c = data;
	const char *id = obs_source_get_unversioned_id(src);
	if (id && !strcmp(id, c->id))
		c->n++;
	return true;
}

static const char *extra_id(int kind)
{
	return kind == 1 ? "totalchatron_poll" : "totalchatron_viewers";
}

static int extra_source_count(int kind)
{
	struct extra_count c = {extra_id(kind), 0};
	obs_enum_sources(count_extra_cb, &c);
	return c.n;
}

static bool add_extra_source(int kind)
{
	obs_source_t *scene_src = obs_frontend_get_current_scene();
	if (!scene_src)
		return false;
	obs_scene_t *scene = obs_scene_from_source(scene_src);
	bool ok = false;
	if (scene) {
		obs_source_t *src = obs_source_create(extra_id(kind),
						      obs_module_text(kind == 1 ? "Encuesta.Fuente" : "Espectadores.Fuente"),
						      NULL, NULL);
		if (src) {
			ok = obs_scene_add(scene, src) != NULL;
			obs_source_release(src);
		}
	}
	obs_source_release(scene_src);
	return ok;
}

static int source_count(void)
{
	int n = 0;
	obs_enum_sources(count_cb, &n);
	return n;
}

static bool add_source_to_current_scene(void)
{
	obs_source_t *scene_src = obs_frontend_get_current_scene();
	if (!scene_src)
		return false;
	obs_scene_t *scene = obs_scene_from_source(scene_src);
	bool ok = false;
	if (scene) {
		obs_source_t *src = obs_source_create("totalchatron_chat", obs_module_text("Fuente.Nombre"), NULL, NULL);
		if (src) {
			obs_sceneitem_t *item = obs_scene_add(scene, src);
			ok = item != NULL;
			obs_source_release(src);
		}
	}
	obs_source_release(scene_src);
	return ok;
}

static bool voice_at(int i, char *name, size_t n)
{
	return tc_ui_voice_at ? tc_ui_voice_at(i, name, n) : false;
}

static void voice_test(void)
{
	struct tc_config c;
	tc_config_get(&c);
	if (tc_hub_voice_say)
		tc_hub_voice_say(obs_module_text("Voz.Prueba"), c.voice_rate, c.voice_volume);
}

static bool data_path(const char *rel, char *out, size_t n)
{
	char *p = obs_module_file(rel);
	char *abs = p ? os_get_abs_path_ptr(p) : NULL;
	bool ok = abs != NULL;
	if (ok)
		snprintf(out, n, "%s", abs);
	bfree(abs);
	bfree(p);
	return ok;
}

static const char *text(const char *key)
{
	return obs_module_text(key);
}

static const struct tc_core_api api = {
	.abi = TC_UI_ABI,
	.text = text,
	.get_config = tc_config_get,
	.set_config = set_config,
	.messages_since = tc_hub_messages_since,
	.status = tc_hub_status,
	.counts = tc_hub_counts,
	.set_paused = tc_hub_set_paused,
	.paused = tc_hub_paused,
	.clear = tc_hub_clear,
	.highlight = tc_hub_highlight,
	.hide = tc_hub_hide,
	.mute_user = tc_hub_mute_user,
	.speak = tc_hub_speak,
	.test_message = tc_hub_test_message,
	.emote_path = emote_path,
	.open_guide = open_guide,
	.check_updates = check_updates,
	.footer = footer,
	.source_count = source_count,
	.add_source_to_current_scene = add_source_to_current_scene,
	.data_path = data_path,
	.voice_at = voice_at,
	.voice_test = voice_test,
	.poll_start = tc_poll_start,
	.poll_stop = tc_poll_stop,
	.poll_clear = tc_poll_clear,
	.poll_get = tc_poll_get,
	.poll_test_vote = tc_hub_test_vote,
	.extra_source_count = extra_source_count,
	.add_extra_source = add_extra_source,
};

const struct tc_core_api *tc_core_api_get(void)
{
	return &api;
}
