/* TotalChatron by DarthPoti - puente con la parte Qt
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include "raster-api.h"
#include "guide-qt.h"
#include "ui-api.h"

struct tc_qt_fns {
	tc_raster_card_fn raster_card;
	tc_raster_free_fn raster_free;
	tc_raster_viewers_fn raster_viewers;
	tc_raster_poll_fn raster_poll;
	tc_raster_load_fonts_fn load_fonts;
	ct_guide_qt_show_fn guide_show;
	ct_codepoti_menu_add_fn menu_add;
	ct_codepoti_menu_check_fn menu_check;
	ct_codepoti_menu_remove_fn menu_remove;
	tc_panel_show_fn panel_show;
	tc_panel_close_fn panel_close;
	tc_panel_state_fn panel_state;
	tc_panel_restore_fn panel_restore;
	tc_dock_create_fn dock_create;
};

/* Carga la parte Qt (en Windows, totalchatron-ui.dll). Llamar una vez al
 * cargar el plugin, desde el hilo principal. */
void tc_qt_init(void);
/* Funciones de la parte Qt (alguna puede ser NULL si no se pudo cargar) */
const struct tc_qt_fns *tc_qt(void);

/* Abre la ventana del panel (hilo de la interfaz). false si no hay Qt. */
bool tc_qt_panel_show(void);
/* La pone plugin-main.c: guarda si la ventana quedo abierta al cerrar OBS */
void tc_panel_remember(bool open, const char *geom);
/* Paneles › TotalChatron (una vez, hilo de la interfaz) */
void tc_qt_dock_add(void);
/* Herramientas › CodePoti › TotalChatron › text (o Herramientas › flat sin Qt) */
void *tc_menu_add(const char *text, const char *flat, int checked, void (*cb)(void *), void *data);
void tc_menu_check(void *item, bool checked);
void tc_menu_shutdown(void);
void tc_pin_module(void);
