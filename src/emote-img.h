/* TotalChatron by DarthPoti - imagenes de emotes (PNG/GIF animado) con libobs
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * OBS 33 solo exporta gs_image_file_ex_* (en Windows, obs.dll ya no trae
 * gs_image_file_init y compania: una DLL que los enlace no carga, error 127).
 * OBS 30-32 solo trae los antiguos. Por eso las funciones se buscan al
 * arrancar y se usa la que haya; sin ninguna, los emotes no se dibujan (el resto sigue igual). */
#pragma once
#include <graphics/graphics.h>
#include <stdbool.h>
#include <stdint.h>

/* Principio comun de gs_image_file y gs_image_file_ex (mismo orden en las dos) */
struct tc_img_head {
	gs_texture_t *texture;
	enum gs_color_format format;
	uint32_t cx;
	uint32_t cy;
	bool is_animated_gif;
	bool frame_updated;
	bool loaded;
};

typedef struct tc_img tc_img_t; /* opaca */

/* false si esta version de OBS no deja cargar imagenes */
bool tc_img_available(void);
/* Todas con el contexto grafico de OBS ya cogido (obs_enter_graphics) */
tc_img_t *tc_img_load(const char *path);
void tc_img_free(tc_img_t *img);
void tc_img_tick(tc_img_t *img, uint64_t elapsed_ns);
void tc_img_update_texture(tc_img_t *img);
const struct tc_img_head *tc_img_head(const tc_img_t *img);
