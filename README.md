<p align="center"><img src="assets/totalchatron-social-1280x640.png" alt="TotalChatron by DarthPoti" width="720"></p>

# TotalChatron by DarthPoti

Multichat nativo para OBS de la gama Tron: el chat de **Twitch, Kick, YouTube, TikTok y Starvios** juntos en un panel dentro de OBS y en tu escena, sin fuentes de navegador y sin iniciar sesión.

**Estado:** beta pública (1.0.0-beta). Probado en OBS 30 y pensado para OBS 33 en Windows, macOS y Linux.

## Qué hace
- **Panel** en ventana aparte (se puede maximizar) y **panel acoplable** (Paneles › TotalChatron): todos los mensajes juntos con el color de su red, filtros por red, búsqueda, columna de actividad en pantallas anchas.
- Con un clic en un mensaje: **destacarlo en la escena**, leerlo en voz alta, ocultarlo o silenciar a esa persona. «Pausar» congela la escena y la voz sin perder mensajes.
- **Fuente en escena nativa** «TotalChatron · Chat»: 11 estilos y 18 fondos gama Tron con vista previa, emotes, animaciones de entrada y formatos columna (1080×1920) y teletipo.
- **Emotes de 7TV, BTTV y FrankerFaceZ** (globales y del canal, también animados) además de los de cada red.
- **Espectadores de todas las redes** (Twitch incluido): en la pantalla completa, encima del chat o en su propia fuente «TotalChatron · Espectadores».
- **Encuestas multired**: tus espectadores votan desde cualquier red escribiendo 1, 2, 3… en el chat; fuente «TotalChatron · Encuesta» con barras del color de cada red.
- **Chat flotante**: ventanita sin bordes siempre encima de juegos y escritorio, con opacidad y modo fijado (los clics la atraviesan).
- **Voz**: lee el chat con las voces que ya trae tu ordenador (todo, solo eventos o solo mods y subs), con voz, velocidad, volumen y «Probar voz».
- **Filtros**: comandos (!), bots conocidos, enlaces, palabras y usuarios bloqueados.
- **Para otros plugins**: emite la señal global `totalchatron_message` con cada mensaje (la usará WelcomeTron).
- Guía de uso al instalar y al actualizar, actualizador integrado y todo en **Herramientas › CodePoti › TotalChatron**.

## Redes y avisos
- **Twitch**: chat público por IRC anónimo (oficial). La cifra de espectadores sale de api.ivr.fi (pública, sin cuenta).
- **Emotes de 7TV, BTTV y FFZ**: de sus API públicas, sin cuenta.
- **Kick, YouTube y TikTok** no tienen una forma oficial y gratuita de leer el chat: TotalChatron lo lee como lo hace su web (TikTok a través de Euler Stream). Si alguna red cambia, solo esa deja de funcionar hasta la siguiente versión y las demás siguen; el plugin lo avisa.
- **Starvios** se lee sin cuenta, igual que su web enseña el chat a cualquiera (no oficial): chat con emotes e insignias, subs, raids, Starvies y espectadores. Opcional: con la clave `stv_` de tu app de Starvios (starvios.com/apps/developers, conectada a tu canal) salen también los follows y, si Starvios cambia su web, TotalChatron pasa solo a su API oficial.
- TotalChatron solo **lee**: no escribe en el chat ni pide contraseñas.

## Instalación
- **Windows**: ejecuta `TotalChatron-<versión>-windows-x64-instalador.exe` con OBS cerrado. Se instala en `C:\ProgramData\obs-studio\plugins\totalchatron\` (si usas OBS portátil, elige esa opción en el instalador).
  - A mano con el zip de Windows: copia `obs-plugins\64bit\totalchatron.dll` a `C:\ProgramData\obs-studio\plugins\totalchatron\` y el contenido de `data\obs-plugins\totalchatron\` a `C:\ProgramData\obs-studio\plugins\totalchatron\data\`.
  - Con OBS 30, 31 o 32 el instalador deja además una copia en `C:\ProgramData\obs-studio\plugins\totalchatron\bin\64bit\`, que es donde lo buscan esas versiones (a mano: copia ahí también `totalchatron.dll`). Cuando actualices a OBS 33 o 34 se usa la carpeta nueva y la copia sobra; el siguiente instalador la quita.
- **macOS**: descomprime el zip de Mac y abre `instalar.command`.
- **Linux**: copia la carpeta `totalchatron` del `.tar.gz` a `~/.config/obs-studio/plugins/`. Para la voz instala `speech-dispatcher` (o `espeak-ng`).

## Compilar
- Linux: `scripts/build-linux.sh` (libobs-dev, libcurl, zlib, qt6-base-dev).
- Windows: `scripts/build-ui-windows.cmd` (MSVC + Qt de obs-deps) y `scripts/build-windows.sh` (MinGW + NSIS).
- macOS: `OBS_SRC=… QT_DIR=… scripts/build-macos.sh`.
- La compilación automática (`.github/workflows/compilar.yml`) hace las tres; con una etiqueta `v*` publica la versión con `scripts/notas-release.sh`.

## Uso de IA
TotalChatron está programado con ayuda de IA (Claude, de Anthropic), con diseño, decisiones y pruebas de DarthPoti y su equipo. No usa código de otros multichats.

## Licencia
GPL-3.0-or-later. Autor: DarthPoti. Letras incluidas (data/fonts, con sus licencias): Oswald, Share Tech Mono y Press Start 2P (SIL OFL 1.1) e Inter (SIL OFL 1.1).
