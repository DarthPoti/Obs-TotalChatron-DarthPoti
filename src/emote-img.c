/* TotalChatron by DarthPoti - imagenes de emotes (ver emote-img.h)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <obs-module.h>
#include <util/bmem.h>
#include <util/threading.h>
#include "emote-img.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

/* Solo para saber cuanto ocupa la estructura antigua (gs_image_file lleva
 * dentro el decodificador de GIF: unos 40 KB). Sus funciones no se enlazan. */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <graphics/image-file.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

/* la nueva (gs_image_file_ex) es mucho mas pequena; margen por si crece */
#define IMG_BYTES (sizeof(gs_image_file_t) + 4096)

struct tc_img {
	union {
		struct tc_img_head head;
		uint64_t align;
	} u;
	uint8_t rest[IMG_BYTES - sizeof(struct tc_img_head)];
};

/* gs_image_alpha_mode: 0 = recta, como la gs_image_file_init de siempre */
#define ALPHA_STRAIGHT 0

static void (*ex_init)(void *img, const char *file, int alpha_mode);
static void (*old_init)(void *img, const char *file);
static void (*fn_free)(void *img);
static void (*fn_init_texture)(void *img);
static bool (*fn_tick)(void *img, uint64_t ns);
static void (*fn_update_texture)(void *img);
static pthread_once_t once = PTHREAD_ONCE_INIT;
static bool ok;

static void *sym(const char *name)
{
#ifdef _WIN32
	HMODULE h = GetModuleHandleW(L"obs.dll");
	return h ? (void *)GetProcAddress(h, name) : NULL;
#else
	return dlsym(RTLD_DEFAULT, name);
#endif
}

#define LOAD(var, name) *(void **)(&var) = sym(name)

static void resolve(void)
{
	LOAD(ex_init, "gs_image_file_ex_init");
	if (ex_init) {
		LOAD(fn_free, "gs_image_file_ex_free");
		LOAD(fn_init_texture, "gs_image_file_ex_init_texture");
		LOAD(fn_tick, "gs_image_file_ex_tick");
		LOAD(fn_update_texture, "gs_image_file_ex_update_texture");
	} else {
		LOAD(old_init, "gs_image_file_init");
		LOAD(fn_free, "gs_image_file_free");
		LOAD(fn_init_texture, "gs_image_file_init_texture");
		LOAD(fn_tick, "gs_image_file_tick");
		LOAD(fn_update_texture, "gs_image_file_update_texture");
	}
	ok = (ex_init || old_init) && fn_free && fn_init_texture && fn_tick && fn_update_texture;
	blog(ok ? LOG_INFO : LOG_WARNING, "[TotalChatron] emotes: %s",
	     !ok ? "esta version de OBS no deja cargar imagenes (no se veran los emotes)"
	     : ex_init ? "gs_image_file_ex (OBS 33 o mas nuevo)"
		       : "gs_image_file (OBS 30-32)");
}

bool tc_img_available(void)
{
	pthread_once(&once, resolve);
	return ok;
}

tc_img_t *tc_img_load(const char *path)
{
	if (!tc_img_available() || !path)
		return NULL;
	tc_img_t *img = bzalloc(sizeof(*img));
	if (ex_init)
		ex_init(img, path, ALPHA_STRAIGHT);
	else
		old_init(img, path);
	fn_init_texture(img);
	if (!img->u.head.texture) {
		fn_free(img);
		bfree(img);
		return NULL;
	}
	return img;
}

void tc_img_free(tc_img_t *img)
{
	if (!img)
		return;
	fn_free(img);
	bfree(img);
}

void tc_img_tick(tc_img_t *img, uint64_t elapsed_ns)
{
	if (img && img->u.head.is_animated_gif)
		fn_tick(img, elapsed_ns);
}

void tc_img_update_texture(tc_img_t *img)
{
	if (img && img->u.head.is_animated_gif)
		fn_update_texture(img);
}

const struct tc_img_head *tc_img_head(const tc_img_t *img)
{
	return &img->u.head;
}
