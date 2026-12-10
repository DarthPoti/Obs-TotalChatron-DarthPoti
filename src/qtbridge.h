/* TotalChatron by DarthPoti - puente con la parte Qt
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include "raster-api.h"

struct tc_qt_fns {
	tc_raster_card_fn raster_card;
	tc_raster_free_fn raster_free;
	tc_raster_load_fonts_fn load_fonts;
};

/* Carga la parte Qt (en Windows, totalchatron-ui.dll). Llamar una vez al
 * cargar el plugin, desde el hilo principal. */
void tc_qt_init(void);
/* Funciones de la parte Qt (alguna puede ser NULL si no se pudo cargar) */
const struct tc_qt_fns *tc_qt(void);
