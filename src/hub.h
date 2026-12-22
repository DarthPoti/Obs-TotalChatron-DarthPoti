/* TotalChatron by DarthPoti - centro de mensajes: conexiones, filtros,
 * historial para el panel, fuentes en escena, voz y senal gama Tron
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "chat.h"
#include "ui-api.h"

void tc_hub_init(void);
/* Espectadores por red (-1 = no se sabe) y total (-1 si ninguno) */
long long tc_hub_viewers(long long out[TC_PLATFORM_COUNT]);     /* carga ajustes y conecta */
void tc_hub_shutdown(void);
void tc_hub_apply_config(void); /* tras cambiar ajustes: reconecta lo que cambie */
/* Entrada comun de todos los mensajes (conectores, pruebas, demo) */
void tc_hub_push(const tc_msg_t *m);

int tc_hub_messages_since(uint64_t seq, struct tc_ui_msg *out, int max);
int tc_hub_status(struct tc_ui_status *out, int max);
void tc_hub_counts(int out[TC_PLATFORM_COUNT]);
void tc_hub_set_paused(bool paused);
bool tc_hub_paused(void);
void tc_hub_clear(void);
bool tc_hub_highlight(uint64_t seq);
bool tc_hub_hide(uint64_t seq);
bool tc_hub_mute_user(uint64_t seq);
bool tc_hub_speak(uint64_t seq);
void tc_hub_test_message(int platform, int kind);
void tc_hub_test_vote(void);
/* Texto a leer en voz alta (lo pone voice.c; NULL = sin voz) */
extern void (*tc_hub_voice_say)(const char *text, int rate, int volume);
