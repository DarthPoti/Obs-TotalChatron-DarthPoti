/* TotalChatron by DarthPoti
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#ifdef TOTALCHATRON_VERSION
#define TC_VERSION TOTALCHATRON_VERSION
#else
#define TC_VERSION "0.0.0-dev"
#endif
#define TC_WIDEN2(x) L##x
#define TC_WIDEN(x) TC_WIDEN2(x)
#define TC_USER_AGENT "TotalChatron/" TC_VERSION " (OBS plugin by DarthPoti)"
#define TC_USER_AGENT_W L"TotalChatron/" TC_WIDEN(TC_VERSION) L" (OBS plugin by DarthPoti)"
/* Algunas webs (YouTube, Kick) solo responden bien a un navegador */
#define TC_BROWSER_UA "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"
#define TC_REPO "DarthPoti/Obs-TotalChatron-DarthPoti"
