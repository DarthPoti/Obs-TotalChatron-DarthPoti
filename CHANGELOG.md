# Historial de TotalChatron by DarthPoti

## 1.0.0
Primera versión estable. Reúne todo lo de las betas:
- Chat de **Twitch, Kick, YouTube, TikTok y Starvios** juntos, sin cuentas ni fuentes de navegador.
- Panel en ventana aparte y panel acoplable, con «Diseño de escena», pestaña «En directo» y lectura a pantalla completa.
- Fuente «TotalChatron · Chat» con 11 estilos y 18 fondos, emotes de cada red y de **7TV, BTTV y FrankerFaceZ** (también animados).
- **Espectadores de todas las redes** (Twitch incluido) y fuente «TotalChatron · Espectadores».
- **Encuestas multired**: se vota escribiendo 1, 2, 3… en cualquier chat; fuente «TotalChatron · Encuesta».
- **Chat flotante** siempre encima, con opacidad y modo fijado.
- Voz con las voces del sistema, filtros, destacar en escena y señal para otros plugins gama Tron.
- Instalador de Windows para **OBS 30 o más nuevo, también OBS 34**: con OBS 30, 31 y 32 el plugin ya aparece (las betas lo dejaban en una carpeta que esas versiones no miran).

## 1.0.0-beta.4
- **Emotes de 7TV, BTTV y FrankerFaceZ** en Twitch y Kick (los globales y los del canal), también los animados: se mueven en la escena, en la ventana y en el chat flotante. Sin cuentas.
- **Contador de espectadores de todas las redes**: Twitch ya da su cifra (sin iniciar sesión), además de Kick, YouTube, TikTok y Starvios. Nueva fuente «TotalChatron · Espectadores» (botón «Añadir contador de espectadores») para ponerlo donde quieras.
- **Encuestas multired** (pestaña Encuesta): pregunta, hasta 6 opciones y duración. Se vota desde cualquier red escribiendo 1, 2, 3… (o !2, !votar 2, el texto de la opción); un voto por persona, que se puede cambiar. Fuente «TotalChatron · Encuesta» con barras del color de cada red, cuenta atrás y ganador; aparece sola y se va al rato de cerrarla. Botón «Voto de prueba».
- **Chat flotante**: ventanita sin bordes siempre encima (juegos en ventana o sin bordes, escritorio). Opacidad del fondo, A− / A+, «Diseño de escena» y «Fijar» (los clics la atraviesan; se suelta desde el panel). Se vuelve a abrir donde estaba al abrir OBS.
- «Diseño de escena» también en el panel acoplable (botón «Escena» abajo).
- Guía: paso nuevo «Encuestas, chat flotante y emotes» (9 pasos) y novedades de la 1.0.

## 1.0.0-beta.3
- Botón «Diseño de escena» en la ventana (pestañas Chat y En directo, y en la pantalla completa): el chat se ve con el mismo estilo y fondo que tienes elegidos para la escena. Se activa y desactiva con el mismo botón y se recuerda al volver a abrir OBS.

## 1.0.0-beta.2
- Guía: paso nuevo «Starvios: con tu usuario», con captura, que explica cómo añadirlo solo con el usuario y cómo crear la clave opcional para los follows.
- Portada y guía con Starvios entre las redes.

## 1.0.0-beta.1
- Nueva red: **Starvios**, sin cuenta: chat con emotes e insignias, subs, raids, Starvies y espectadores. Con la clave `stv_` de tu app (opcional, botón «Crear clave») salen también los follows y queda la API oficial de respaldo.
- Primera versión: chat de Twitch, Kick, YouTube y TikTok juntos, sin cuentas ni fuentes de navegador.
- Panel en ventana aparte (maximizable) y panel acoplable, con filtros por red, búsqueda, destacar en escena, ocultar, silenciar y leer en voz alta.
- Fuente «TotalChatron · Chat» nativa: 11 estilos y 18 fondos gama Tron, emotes (GIF animados), animaciones de entrada, formatos columna y teletipo.
- Voz con las voces del sistema (Windows, macOS y Linux): todo, solo eventos o mods y subs; voz, velocidad, volumen y botón «Probar voz».
- Filtros: comandos, bots conocidos, enlaces, palabras y usuarios bloqueados.
- Señal `totalchatron_message` para otros plugins gama Tron (WelcomeTron).
- Guía de uso con capturas, actualizador integrado e instalador común CodePoti.
- Letra del chat del panel ajustable (A− / A+ o Ctrl + rueda) y pestaña «En directo».
- Lectura a pantalla completa en el monitor que elijas (o un prompter): solo el chat, las redes que quieres ver y A− / A+; Esc para salir. Es una ventana aparte: no se minimiza ni se cierra con el panel.
- Espectadores en directo (total y por red) en la pantalla completa y, si quieres, en una barra centrada encima del chat en escena (propiedad «Mostrar espectadores encima del chat»). Kick, YouTube y TikTok (Twitch no da la cifra sin iniciar sesión: llegará en una próxima versión).
- La ventana del panel se vuelve a abrir, donde estaba, si cerraste OBS con ella abierta.
- Kick: los mensajes ya no salen repetidos. Además, ningún mensaje se repite aunque una red reconecte.
- Voz en Linux: OBS ya no puede quedarse colgado al cerrar si speech-dispatcher no responde.
- Propiedades de cada fuente: tamaño de letra propio y disposición vertical u horizontal (cinta que pasa, con cualquier estilo). Al cambiar estilo o tamaño, lo que se ve se redibuja al momento.
