/* TotalChatron by DarthPoti - tabla de funciones del nucleo para el panel
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "ui-api.h"

const struct tc_core_api *tc_core_api_get(void);
/* Los ponen guide.c, updater.c y voice.c al arrancar */
extern void (*tc_ui_open_guide)(void);
extern void (*tc_ui_check_updates)(void);
extern bool (*tc_ui_voice_at)(int i, char *name, size_t n);
