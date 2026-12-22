/* TotalChatron by DarthPoti - ajustes (se guardan en ajustes.json)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TC_MAX_CHANNELS 8

struct tc_channel_cfg {
	int platform; /* tc_platform_t */
	char channel[128];
	bool enabled;
	char key[128]; /* clave de la API de la red (Starvios: stv_...); vacia si no hace falta */
};

enum tc_voice_mode { TC_VOICE_ALL = 0, TC_VOICE_EVENTS, TC_VOICE_MODS_SUBS };

/* Estructura plana (sin punteros): se copia tal cual entre el nucleo y el
 * panel (en Windows, entre MinGW y MSVC). */
struct tc_config {
	struct tc_channel_cfg ch[TC_MAX_CHANNELS];
	int num_ch;
	/* fuente en escena */
	char style[32];      /* "tactico", "neon"... */
	char background[32]; /* "placa", "sin"... */
	int font_px;         /* 12-40 */
	int max_msgs;        /* 1-30 */
	bool show_events;    /* subs, regalos, raids... */
	bool show_platform[5]; /* tc_platform_t */
	/* voz */
	bool voice_on;
	int voice_mode;   /* tc_voice_mode */
	int voice_rate;   /* -10..10 */
	int voice_volume; /* 0-100 */
	bool voice_names; /* decir "fulano dice" */
	char voice[128];  /* nombre de la voz; vacio = la del sistema */
	/* panel (solo la ventana de OBS, no la escena) */
	int panel_px; /* letra de la lista del chat, 10-40 */
	int live_px;  /* letra de la pestana En directo y de la lectura, 12-72 */
	int prompt_mask; /* redes en la lectura a pantalla completa (bit = plataforma) */
	bool panel_scene; /* chat de la ventana con el diseno de la escena */
	/* chat flotante (ventana siempre encima, transparente) */
	bool float_open;      /* abierto al cerrar OBS: se vuelve a abrir */
	int float_px;         /* letra, 10-72 */
	int float_alpha;      /* opacidad del fondo de los mensajes, 0-100 */
	char float_geom[256]; /* posicion y tamano (base64 de Qt) */
	/* filtros */
	bool hide_commands; /* mensajes que empiezan por ! */
	bool hide_bots;     /* Nightbot, StreamElements, Moobot... */
	bool hide_links;
	char blocked_words[1024]; /* separadas por comas */
	char blocked_users[1024]; /* separados por comas, en minusculas */
};

void tc_config_defaults(struct tc_config *c);
void tc_config_load(void);
void tc_config_get(struct tc_config *out);
/* Guarda en disco (no aplica: eso lo hace tc_hub_apply_config) */
void tc_config_set(const struct tc_config *in);
/* Solo en memoria, sin guardar (pruebas: TOTALCHATRON_CANALES) */
void tc_config_set_temp(const struct tc_config *in);
/* Anade un usuario a la lista de silenciados (minusculas) y guarda */
void tc_config_block_user(const char *user);

#ifdef __cplusplus
}
#endif
