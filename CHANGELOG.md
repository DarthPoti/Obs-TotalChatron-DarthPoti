# Historial de TotalChatron by DarthPoti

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
