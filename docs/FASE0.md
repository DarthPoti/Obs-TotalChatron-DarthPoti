# TotalChatron · Informe de la fase 0
Autor: DarthPoti · 2026-12-10

Los cuatro chats se leen desde nuestro propio código (C, sin dependencias nuevas) y la fuente
nativa dibuja el chat con emotes animados gastando ~0,3 ms de CPU por fotograma.

## Conectores (Linux, chats reales en directo)
| Red | Cómo | Prueba | Resultado |
| --- | --- | --- | --- |
| Twitch | IRC anónimo por WebSocket | kaicenat, 15 s | 121 mensajes, emotes, insignias; primer mensaje a 0,8 s |
| Kick | Conexión de invitado de su web (Centrifugo), solo lectura | xqc, 20 s | 23 mensajes; primer mensaje a 1,6 s |
| YouTube | Lectura pública del chat (beta) | @LofiGirl, 25 s | 80 mensajes + 2 pagos, emojis propios del canal |
| TikTok | Firma gratis de Euler Stream + WebSocket propio (protobuf y gzip nuestros) | @aljazeeraenglish, 30 s | 23 mensajes + 3 avisos; primer mensaje a 1,9 s |

- Parar cualquier conector: 0,0 ms (los hilos no hacen esperar a OBS).
- Los 4 pasados por AddressSanitizer y UBSan: sin errores de memoria.
- Kick cambió en 2026 su chat en tiempo real: la vieja conexión Pusher ya no funciona (clave fuera de
  su clúster). Ahora: `POST web.kick.com/api/v1/realtime/auth/connection` (permiso de invitado, 45 min)
  y WebSocket Centrifugo; los eventos llegan igual que antes (`App\Events\ChatMessageEvent`...).
- TikTok: saber si un canal está en directo usa la consulta pública de la web de TikTok; la firma de
  Euler es gratis, sin clave, límite 1.500 peticiones/min por IP; solo recibe el id de la sala.
  Hay que llamarla con un User-Agent propio (Cloudflare bloquea el de Python).
- YouTube: la página del directo pesa ~1,4 MB (el límite de respuesta sube a 8 MB).

## Fuente nativa (OBS 30 de Ubuntu, Mesa por software, xvfb)
| Prueba | CPU por fotograma (dibujo) | Tarjeta nueva (hilo aparte) |
| --- | --- | --- |
| Mensajes de prueba, 6/s, 11 en pantalla, emote GIF animado | media 0,31 ms, p95 0,47 ms | 0,76 ms cada una |
| Chats reales de las 4 redes a la vez (314 mensajes en 20 s) | media 0,30 ms, p95 0,45 ms | 0,57 ms cada una |

- Cómo: cada mensaje se dibuja una vez como tarjeta (Qt QPainter en un hilo propio) y se sube a la
  GPU; por fotograma solo se pintan rectángulos. Emotes animados = texturas GIF de libobs encima.
- Estilo Táctico + fondo Placa de Patricia (chip de red, nombre en color de la red, aviso con barra
  y rótulo Oswald, entrada deslizando 220 ms, fundido arriba).
- Capturas: `multichat/fase0/` en la carpeta del proyecto.

## Pendiente para la fase 1
- Windows (WinHTTP) y Mac en CI; medir frente a una fuente de navegador en un OBS real con obs-browser.
- Emotes WebP animados (7TV) y APNG: libobs solo anima GIF.
- Panel (ventana + acoplable), guía, instalador, menú Herramientas › CodePoti, voz, filtros, destacado,
  11 estilos y 18 fondos, señal para la gama Tron, logo con la norma nueva (TOTALCHA claro + TRON azul).

## Cómo repetir
```
sudo apt install libobs-dev obs-studio libcurl4-openssl-dev qt6-base-dev xvfb
./tests/build.sh && ./build-tests/chat_cli twitch kaicenat 15
cmake -S . -B build && cmake --build build
g++ -std=c++17 -fPIC $(pkg-config --cflags libobs Qt6Gui) -o build/render_harness tests/render_harness.cpp $(pkg-config --libs libobs Qt6Gui) -ldl
TOTALCHATRON_DEMO=6 TOTALCHATRON_DEMO_EMOTE=$PWD/tests/assets/emote-prueba.gif xvfb-run -a build/render_harness build/totalchatron.so data /tmp 20
TOTALCHATRON_CANALES="twitch:canal,kick:canal,youtube:@canal,tiktok:@canal" xvfb-run -a build/render_harness build/totalchatron.so data /tmp 20
```
