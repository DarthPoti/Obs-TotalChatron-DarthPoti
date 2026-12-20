/* TotalChatron by DarthPoti - dibujo de tarjetas de chat (interfaz en C)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * El dibujo usa Qt (QPainter + QTextDocument). En macOS y Linux va dentro
 * del plugin; en Windows va en totalchatron-ui.dll (MSVC, como el Qt de OBS)
 * y el resto del plugin (MinGW) solo la llama en C. La memoria que reserva
 * la DLL la libera la DLL (tc_raster_free): son CRT distintos. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(CT_GUIDE_DLL)
#define TC_UI_API __declspec(dllexport)
#else
#define TC_UI_API
#endif

#define TC_RASTER_ABI 2

struct tc_raster_emote_in {
	size_t start, len; /* bytes dentro de text */
};

/* Estilo de la tarjeta (valores ya escalados a pixeles) */
struct tc_raster_style {
	const char *id;         /* estilo: "tactico"... */
	const char *background; /* fondo: "placa"... */
	int width;          /* ancho maximo de la tarjeta */
	int font_px;
	int pad_x, pad_y, radius;
	uint32_t bg;        /* 0xAARRGGBB */
	uint32_t text;      /* 0xAARRGGBB */
	const char *font_body;  /* "Inter" */
	const char *font_label; /* "Oswald" */
};

struct tc_raster_in {
	int platform;   /* tc_platform_t */
	int kind;       /* tc_event_t */
	uint32_t flags; /* TC_F_* */
	const char *user, *color, *text, *amount;
	const char *time;     /* "21:04" (Terminal, Ventana) */
	const char *label;    /* rotulo de evento ("SUSCRIPCION", "DESTACADO"...) o NULL */
	uint32_t label_color; /* 0xAARRGGBB */
	const struct tc_raster_emote_in *emotes;
	int num_emotes;
	const struct tc_raster_style *style;
};

struct tc_raster_rect {
	float x, y, w, h;
};

struct tc_raster_out {
	int width, height, stride; /* RGBA premultiplicado */
	uint8_t *rgba;
	struct tc_raster_rect *emotes; /* uno por emote de entrada, en orden */
	int num_emotes;
};

/* Dibuja una tarjeta (cualquier hilo). Devuelve 1 si ha ido bien. */
TC_UI_API int tc_raster_card(int abi, const struct tc_raster_in *in, struct tc_raster_out *out);
typedef int (*tc_raster_card_fn)(int abi, const struct tc_raster_in *in, struct tc_raster_out *out);
TC_UI_API void tc_raster_free(struct tc_raster_out *out);
typedef void (*tc_raster_free_fn)(struct tc_raster_out *out);
/* Barra de espectadores (encima del chat en escena) */
struct tc_raster_viewers_in {
	const struct tc_raster_style *style;
	const char *label;    /* "ESPECTADORES" (traducido) */
	long long total;      /* -1 = no se sabe */
	long long per[5];     /* por red (tc_platform_t); -1 = no sale, -2 = sale con «—» */
	const char *thousands; /* separador de miles: "." o "," */
};
TC_UI_API int tc_raster_viewers(int abi, const struct tc_raster_viewers_in *in, struct tc_raster_out *out);
typedef int (*tc_raster_viewers_fn)(int abi, const struct tc_raster_viewers_in *in, struct tc_raster_out *out);
/* Registra las letras .ttf/.otf de una carpeta (UTF-8). Devuelve cuantas. */
TC_UI_API int tc_raster_load_fonts(int abi, const char *dir);
typedef int (*tc_raster_load_fonts_fn)(int abi, const char *dir);

#ifdef __cplusplus
}
#endif
