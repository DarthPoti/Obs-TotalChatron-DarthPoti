/* TotalChatron by DarthPoti - encuestas multired
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include "chat.h"
#include "ui-api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Abre una encuesta (cierra la anterior). seconds = 0: sin limite. */
bool tc_poll_start(const char *question, const char *const *options, int n, int seconds);
/* Cierra la votacion (los resultados se quedan a la vista) */
void tc_poll_stop(void);
/* Quita la encuesta de la escena y del panel */
void tc_poll_clear(void);
/* Copia el estado (cierra sola la encuesta si se acabo el tiempo) */
void tc_poll_get(struct tc_ui_poll *out);
/* Mira si un mensaje de chat es un voto ("1", "!2", "!votar 3", el texto de
 * una opcion...) y lo cuenta. Una persona = un voto (puede cambiarlo). */
void tc_poll_message(const tc_msg_t *m);
void tc_poll_shutdown(void);

#ifdef __cplusplus
}
#endif
