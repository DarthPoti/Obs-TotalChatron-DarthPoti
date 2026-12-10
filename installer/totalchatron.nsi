; TotalChatron by DarthPoti - instalador para Windows (NSIS) con la plantilla comun CodePoti
; Copyright (C) 2026 DarthPoti
; SPDX-License-Identifier: GPL-3.0-or-later
;
; makensis -DVERSION=x.y.z -DPKG=<paquete> -DOUTFILE=<exe> totalchatron.nsi

!define CP_ID     "totalchatron"
!define CP_NOMBRE "TotalChatron"
!define CP_FRASE  "el multichat de OBS con Twitch, Kick, YouTube y TikTok en un solo sitio"

!include "${__FILEDIR__}\codepoti-instalador.nsh"
