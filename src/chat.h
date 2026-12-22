/* TotalChatron by DarthPoti - mensajes de chat comunes a todas las redes
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	TC_TWITCH = 0,
	TC_KICK,
	TC_YOUTUBE,
	TC_TIKTOK,
	TC_STARVIOS,
	TC_PLATFORM_COUNT
} tc_platform_t;

typedef enum {
	TC_EV_CHAT = 0,    /* mensaje normal */
	TC_EV_NOTICE,      /* sub, resub, regalo de subs, raid, host... (texto de aviso) */
	TC_EV_PAID,        /* bits, Super Chat, regalo de TikTok, kicks: lleva cantidad */
	TC_EV_DELETE_MSG,  /* moderacion: borrar el mensaje con id = target_id */
	TC_EV_DELETE_USER, /* moderacion: borrar todo de user_id = target_id */
	TC_EV_CLEAR,       /* moderacion: vaciar el chat */
	TC_EV_STATUS,      /* estado de la conexion (texto en status) */
	TC_EV_VIEWERS,     /* espectadores del directo ahora (en amount; -1 = no se sabe) */
} tc_event_t;

/* Insignias/rol (se combinan) */
enum {
	TC_F_OWNER = 1 << 0,
	TC_F_MOD = 1 << 1,
	TC_F_VIP = 1 << 2,
	TC_F_SUB = 1 << 3, /* sub en Twitch/Kick, miembro en YouTube, suscriptor en TikTok */
	TC_F_FIRST = 1 << 4, /* primer mensaje en el canal (Twitch) */
	TC_F_VERIFIED = 1 << 5,
	TC_F_HIGHLIGHT = 1 << 6, /* destacado desde el panel (no viene de la red) */
	TC_F_TEST = 1 << 7,      /* mensaje de prueba del panel */
};

typedef enum {
	TC_ST_CONNECTING = 0,
	TC_ST_CONNECTED,
	TC_ST_WAITING_LIVE, /* el canal no esta en directo (YouTube/TikTok) */
	TC_ST_ERROR,
	TC_ST_STOPPED,
} tc_status_t;

/* Emote dentro del texto: bytes [start, start+len) del texto UTF-8 */
typedef struct {
	size_t start, len;
	char *url;
} tc_emote_t;

typedef struct {
	tc_platform_t platform;
	tc_event_t kind;
	const char *channel;  /* canal configurado (sin #/@) */
	char *id;             /* id del mensaje en la plataforma */
	char *user;           /* nombre visible */
	char *user_id;
	char *color;          /* #RRGGBB o NULL */
	char *text;           /* UTF-8 */
	uint32_t flags;       /* TC_F_* */
	int sub_months;
	double amount;        /* bits, monedas, importe... */
	char *amount_text;    /* "5,00 €", "100 bits", "Rosa x5" */
	char *target_id;      /* moderacion */
	tc_emote_t *emotes;
	size_t num_emotes;
	tc_status_t status;   /* solo en TC_EV_STATUS */
	char *status_text;
} tc_msg_t;

const char *tc_platform_name(tc_platform_t p);
void tc_msg_free(tc_msg_t *m); /* libera los campos (no la estructura) */
void tc_msg_add_emote(tc_msg_t *m, size_t start, size_t len, const char *url);

/* Recibe cada mensaje desde el hilo del conector: copiar lo que haga falta,
 * no llamar a OBS desde aqui con candados propios cogidos. */
typedef void (*tc_msg_cb)(void *data, const tc_msg_t *msg);

typedef struct tc_conn tc_conn_t;

/* Arranca un conector en su propio hilo. channel: nombre del canal
 * (Twitch/Kick: usuario; YouTube: @handle, URL o id de video; TikTok: @usuario;
 * Starvios: usuario). key: clave de la red si la necesita (Starvios: stv_...), o NULL. */
tc_conn_t *tc_conn_start(tc_platform_t p, const char *channel, const char *key, tc_msg_cb cb, void *data);
/* Para el conector. No espera al hilo (se libera solo al terminar). */
void tc_conn_stop(tc_conn_t *c);

#ifdef __cplusplus
}
#endif
