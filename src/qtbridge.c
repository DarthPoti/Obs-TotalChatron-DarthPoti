/* TotalChatron by DarthPoti - puente con la parte Qt
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * En Windows la parte Qt va en totalchatron-ui.dll (compilada con MSVC como
 * el Qt de OBS) y el plugin, compilado con MinGW, solo la llama en C. En
 * macOS y Linux va dentro del propio plugin. */
#include <obs-module.h>
#include <util/platform.h>
#include "qtbridge.h"

static struct tc_qt_fns fns;

#ifdef _WIN32
#include <windows.h>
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
			fns.raster_card = (tc_raster_card_fn)(void *)GetProcAddress(h, "tc_raster_card");
			fns.raster_free = (tc_raster_free_fn)(void *)GetProcAddress(h, "tc_raster_free");
			fns.load_fonts = (tc_raster_load_fonts_fn)(void *)GetProcAddress(h, "tc_raster_load_fonts");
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
	fns.load_fonts = tc_raster_load_fonts;
}
#endif

const struct tc_qt_fns *tc_qt(void)
{
	return &fns;
}
