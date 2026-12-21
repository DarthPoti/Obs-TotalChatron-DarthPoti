/* TotalChatron by DarthPoti - puente con la parte Qt (dibujo, panel, guia y
 * menu CodePoti)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * En Windows la parte Qt va en totalchatron-ui.dll (compilada con MSVC como
 * el Qt de OBS) y el plugin, compilado con MinGW, solo la llama en C. En
 * macOS y Linux va dentro del propio plugin. */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE /* dladdr */
#endif
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include "qtbridge.h"
#include "ui-core.h"

static struct tc_qt_fns fns;

#ifdef _WIN32
#include <windows.h>
#define LOAD(field, type, name) fns.field = (type)(void *)GetProcAddress(h, name)
void tc_qt_init(void)
{
	static bool tried = false;
	if (tried)
		return;
	tried = true;
	char *rel = obs_module_file("totalchatron-ui.dll");
	/* obs_module_file da una ruta relativa con '/': LoadLibraryEx con
	 * LOAD_WITH_ALTERED_SEARCH_PATH necesita una ruta absoluta con '\\' */
	char *path = rel ? os_get_abs_path_ptr(rel) : NULL;
	DWORD err = 0;
	if (path) {
		for (char *c = path; *c; c++)
			if (*c == '/')
				*c = '\\';
		int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
		wchar_t *w = bzalloc(sizeof(wchar_t) * (n > 0 ? n : 1));
		MultiByteToWideChar(CP_UTF8, 0, path, -1, w, n);
		HMODULE h = LoadLibraryExW(w, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
		err = h ? 0 : GetLastError();
		if (!h)
			h = LoadLibraryW(w);
		bfree(w);
		if (h) {
			LOAD(raster_card, tc_raster_card_fn, "tc_raster_card");
			LOAD(raster_free, tc_raster_free_fn, "tc_raster_free");
			LOAD(raster_viewers, tc_raster_viewers_fn, "tc_raster_viewers");
			LOAD(raster_poll, tc_raster_poll_fn, "tc_raster_poll");
			LOAD(load_fonts, tc_raster_load_fonts_fn, "tc_raster_load_fonts");
			LOAD(guide_show, ct_guide_qt_show_fn, "ct_guide_qt_show");
			LOAD(menu_add, ct_codepoti_menu_add_fn, "ct_codepoti_menu_add");
			LOAD(menu_check, ct_codepoti_menu_check_fn, "ct_codepoti_menu_check");
			LOAD(menu_remove, ct_codepoti_menu_remove_fn, "ct_codepoti_menu_remove");
			LOAD(panel_show, tc_panel_show_fn, "tc_panel_show");
			LOAD(panel_close, tc_panel_close_fn, "tc_panel_close");
			LOAD(panel_state, tc_panel_state_fn, "tc_panel_state");
			LOAD(panel_restore, tc_panel_restore_fn, "tc_panel_restore");
			LOAD(dock_create, tc_dock_create_fn, "tc_dock_create");
		}
	}
	if (!fns.raster_card || !fns.raster_free)
		blog(LOG_WARNING, "[TotalChatron] no se pudo cargar la parte Qt (%s, error %lu/%lu)",
		     path ? path : "sin ruta", (unsigned long)err, (unsigned long)GetLastError());
	bfree(path);
	bfree(rel);
}
#else
void tc_qt_init(void)
{
	fns.raster_card = tc_raster_card;
	fns.raster_free = tc_raster_free;
	fns.raster_viewers = tc_raster_viewers;
	fns.raster_poll = tc_raster_poll;
	fns.load_fonts = tc_raster_load_fonts;
	fns.guide_show = ct_guide_qt_show;
	fns.menu_add = ct_codepoti_menu_add;
	fns.menu_check = ct_codepoti_menu_check;
	fns.menu_remove = ct_codepoti_menu_remove;
	fns.panel_show = tc_panel_show;
	fns.panel_close = tc_panel_close;
	fns.panel_state = tc_panel_state;
	fns.panel_restore = tc_panel_restore;
	fns.dock_create = tc_dock_create;
}
#endif

const struct tc_qt_fns *tc_qt(void)
{
	return &fns;
}

bool tc_qt_panel_show(void)
{
	if (!fns.panel_show || !obs_frontend_get_main_window())
		return false;
	return fns.panel_show(TC_UI_ABI, tc_core_api_get()) != 0;
}

static bool dock_added = false;

/* Paneles › TotalChatron (acoplable junto a Escenas, Fuentes...) */
void tc_qt_dock_add(void)
{
	/* sin ventana de OBS (pruebas sin interfaz) no hay QApplication */
	if (dock_added || !fns.dock_create || !obs_frontend_get_main_window())
		return;
	void *w = fns.dock_create(TC_UI_ABI, tc_core_api_get());
	if (w && obs_frontend_add_dock_by_id("totalchatron-dock", obs_module_text("Dock.Titulo"), w))
		dock_added = true;
}

static bool exit_hooked = false;

static void on_exit_event(enum obs_frontend_event ev, void *data)
{
	(void)data;
	if (ev != OBS_FRONTEND_EVENT_EXIT)
		return;
	void *mw = obs_frontend_get_main_window();
	if (fns.panel_state) {
		char geom[512] = "";
		int open = fns.panel_state(geom, sizeof(geom));
		tc_panel_remember(open != 0, geom);
	}
	if (fns.panel_close)
		fns.panel_close();
	if (fns.menu_remove && mw)
		fns.menu_remove(CT_GUIDE_ABI, mw, "TotalChatron");
}

void tc_menu_shutdown(void)
{
	if (exit_hooked) {
		obs_frontend_remove_event_callback(on_exit_event, NULL);
		exit_hooked = false;
	}
}

void *tc_menu_add(const char *text, const char *flat, int checked, void (*cb)(void *), void *data)
{
	void *mw = obs_frontend_get_main_window();
	if (!exit_hooked) {
		obs_frontend_add_event_callback(on_exit_event, NULL);
		exit_hooked = true;
	}
	if (fns.menu_add && mw) {
		void *item = fns.menu_add(CT_GUIDE_ABI, mw, "totalchatron", "TotalChatron", text, checked, cb, data);
		if (item)
			return item;
	}
	obs_frontend_add_tools_menu_item(flat, cb, data);
	return NULL;
}

void tc_menu_check(void *item, bool checked)
{
	if (item && fns.menu_check)
		fns.menu_check(item, checked ? 1 : 0);
}

#ifdef _WIN32
void tc_pin_module(void)
{
	HMODULE h = NULL;
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
				(LPCWSTR)(void *)tc_pin_module, &h))
		blog(LOG_WARNING, "[TotalChatron] no se pudo fijar el modulo en memoria");
}
#else
#include <dlfcn.h>
void tc_pin_module(void)
{
	Dl_info info;
	if (dladdr((void *)tc_pin_module, &info) && info.dli_fname) {
		void *h = dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE);
		if (!h)
			blog(LOG_WARNING, "[TotalChatron] no se pudo fijar el modulo en memoria");
	}
}
#endif
