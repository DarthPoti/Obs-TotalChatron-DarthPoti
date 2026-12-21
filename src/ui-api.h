/* TotalChatron by DarthPoti - interfaz en C entre el nucleo y el panel Qt
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * El panel (Qt, C++) solo habla con el nucleo por esta tabla de funciones.
 * En Windows el panel va en totalchatron-ui.dll (MSVC) y el nucleo es MinGW:
 * nunca se pasan objetos ni memoria entre los dos, solo tipos simples y
 * estructuras planas copiadas en buferes del que llama. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TC_UI_ABI 4
#define TC_UI_MAX_EMOTES 20

struct tc_ui_emote {
	int start, len; /* bytes dentro de text */
	char url[200];
};

/* Un mensaje del historial (el panel lo pide por numero de orden) */
struct tc_ui_msg {
	uint64_t seq;
	int platform, kind;
	uint32_t flags;
	int64_t time_ms; /* hora local del mensaje, ms desde 1970 */
	char user[96];
	char color[16];
	char text[600];
	char amount[96];
	char channel[64];
	struct tc_ui_emote emotes[TC_UI_MAX_EMOTES];
	int num_emotes;
	bool filtered;    /* no sale en escena (filtros) */
	bool hidden;      /* ocultado desde el panel o por moderacion */
	bool highlighted; /* destacado en escena */
};

/* Encuesta multired (se vota escribiendo 1, 2, 3... en cualquier chat) */
#define TC_POLL_MAX 6
enum { TC_POLL_NONE, TC_POLL_OPEN, TC_POLL_CLOSED };
struct tc_ui_poll {
	int state; /* TC_POLL_* */
	uint32_t rev; /* sube con cada cambio (votos, abrir, cerrar) */
	char question[160];
	int num_options;
	char options[TC_POLL_MAX][80];
	int votes[TC_POLL_MAX][5]; /* por opcion y red (tc_platform_t) */
	int total;
	int duration;     /* segundos; 0 = sin limite */
	int seconds_left; /* -1 = sin limite */
	int64_t closed_ms; /* cuando se cerro (ms desde 1970), 0 si sigue abierta */
};

/* Estado de cada canal configurado */
struct tc_ui_status {
	int platform;
	char channel[128];
	bool enabled;
	int status; /* tc_status_t */
	char text[160];
	long long viewers; /* espectadores ahora; -1 = no se sabe */
};

struct tc_core_api {
	int abi;
	const char *(*text)(const char *key); /* textos traducidos */
	/* ajustes (estructura plana) */
	void (*get_config)(struct tc_config *out);
	void (*set_config)(const struct tc_config *in); /* guarda y aplica */
	/* mensajes nuevos desde seq (exclusivo), del mas viejo al mas nuevo */
	int (*messages_since)(uint64_t seq, struct tc_ui_msg *out, int max);
	int (*status)(struct tc_ui_status *out, int max);
	void (*counts)(int out[5]); /* por red (tc_platform_t) */
	/* acciones */
	void (*set_paused)(bool paused);
	bool (*paused)(void);
	void (*clear)(void);
	bool (*highlight)(uint64_t seq);
	bool (*hide)(uint64_t seq);
	bool (*mute_user)(uint64_t seq);
	bool (*speak)(uint64_t seq);
	void (*test_message)(int platform, int kind);
	/* ruta local de un emote (lo descarga si hace falta; puede tardar:
	 * llamarlo fuera del hilo de la interfaz). false si no se pudo. */
	bool (*emote_path)(const char *url, char *out, size_t n);
	/* guia y actualizaciones */
	void (*open_guide)(void);
	void (*check_updates)(void);
	/* "TotalChatron 1.0.0 by DarthPoti" */
	const char *(*footer)(void);
	/* fuentes "TotalChatron · Chat" en las escenas y crear una en la actual */
	int (*source_count)(void);
	bool (*add_source_to_current_scene)(void);
	/* ruta absoluta de un archivo o carpeta de data/ del plugin */
	bool (*data_path)(const char *rel, char *out, size_t n);
	/* voces del sistema (para la lista); false si i se pasa */
	bool (*voice_at)(int i, char *name, size_t n);
	/* dice una frase de prueba con la voz, velocidad y volumen guardados */
	void (*voice_test)(void);
	/* encuestas multired */
	bool (*poll_start)(const char *question, const char *const *options, int n, int seconds);
	void (*poll_stop)(void);
	void (*poll_clear)(void);
	void (*poll_get)(struct tc_ui_poll *out);
	void (*poll_test_vote)(void);
	/* fuentes «TotalChatron · Encuesta» / «· Espectadores» en las escenas y
	 * crear una en la actual (kind: 1 encuesta, 2 espectadores) */
	int (*extra_source_count)(int kind);
	bool (*add_extra_source)(int kind);
};

#if defined(_WIN32) && defined(CT_GUIDE_DLL)
#define TC_PANEL_API __declspec(dllexport)
#else
#define TC_PANEL_API
#endif

/* Abre (o trae al frente) la ventana del panel (ventana aparte, maximizable) */
TC_PANEL_API int tc_panel_show(int abi, const struct tc_core_api *api);
typedef int (*tc_panel_show_fn)(int abi, const struct tc_core_api *api);
/* Panel compacto para acoplar en OBS: devuelve un QWidget* que pasa a ser de OBS */
TC_PANEL_API void *tc_dock_create(int abi, const struct tc_core_api *api);
typedef void *(*tc_dock_create_fn)(int abi, const struct tc_core_api *api);
/* Al cerrar OBS */
TC_PANEL_API void tc_panel_close(void);
typedef void (*tc_panel_close_fn)(void);
/* Al cerrar OBS, antes de tc_panel_close: 1 si la ventana estaba abierta;
 * deja en geom su posicion y tamano (texto, base64) para la proxima vez */
TC_PANEL_API int tc_panel_state(char *geom, size_t n);
typedef int (*tc_panel_state_fn)(char *geom, size_t n);
/* Al abrir OBS: abre la ventana donde estaba (geom de tc_panel_state o "") */
TC_PANEL_API int tc_panel_restore(int abi, const struct tc_core_api *api, const char *geom);
typedef int (*tc_panel_restore_fn)(int abi, const struct tc_core_api *api, const char *geom);

#ifdef __cplusplus
}
#endif
