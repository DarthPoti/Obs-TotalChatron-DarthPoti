/* TotalChatron by DarthPoti - emotes de 7TV, BetterTTV y FrankerFaceZ
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "chat.h"

/* El conector avisa del id del canal en su red (Twitch: room-id; Kick: user_id)
 * y se descargan en segundo plano los emotes globales y los del canal. */
void tc_emotes3p_channel(int platform, const char *channel, const char *platform_user_id);
/* Convierte en emote cada palabra del mensaje que sea un emote de 7TV/BTTV/FFZ */
void tc_emotes3p_apply(tc_msg_t *m);
void tc_emotes3p_shutdown(void);
