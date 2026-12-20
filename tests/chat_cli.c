/* TotalChatron by DarthPoti - prueba de conectores sin OBS
 * Uso: chat_cli <twitch|kick|youtube|tiktok> <canal> [segundos] [--quiet]
 * Imprime cada mensaje y al final un resumen (mensajes, emotes, latencia de arranque). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>
#include <util/bmem.h>
#include <util/platform.h>
#include <util/threading.h>
#include "../src/chat.h"

static volatile long n_chat, n_notice, n_paid, n_del, n_emotes, n_flags;
static uint64_t t0, t_first;
static bool quiet;
static const char *kinds[] = {"CHAT", "AVISO", "PAGO", "BORRA", "BORRA-USUARIO", "VACIA", "ESTADO"};

static void on_msg(void *data, const tc_msg_t *m)
{
	(void)data;
	switch (m->kind) {
	case TC_EV_CHAT: os_atomic_inc_long(&n_chat); break;
	case TC_EV_NOTICE: os_atomic_inc_long(&n_notice); break;
	case TC_EV_PAID: os_atomic_inc_long(&n_paid); break;
	case TC_EV_DELETE_MSG: case TC_EV_DELETE_USER: case TC_EV_CLEAR: os_atomic_inc_long(&n_del); break;
	default: break;
	}
	if (m->kind <= TC_EV_PAID && !t_first)
		t_first = os_gettime_ns();
	if (m->num_emotes)
		n_emotes += (long)m->num_emotes;
	if (m->flags)
		os_atomic_inc_long(&n_flags);
	if (quiet && m->kind != TC_EV_STATUS && m->kind != TC_EV_VIEWERS)
		return;
	if (m->kind == TC_EV_VIEWERS) {
		printf("[%s] ESPECTADORES %.0f\n", tc_platform_name(m->platform), m->amount);
	} else if (m->kind == TC_EV_STATUS) {
		printf("[%s] ESTADO %d: %s\n", tc_platform_name(m->platform), m->status, m->status_text ? m->status_text : "");
	} else {
		printf("[%s] %s %s%s%s (%s) f=%x: %s", tc_platform_name(m->platform), kinds[m->kind],
		       m->user ? m->user : "", m->color ? " " : "", m->color ? m->color : "", m->id ? m->id : "-", m->flags,
		       m->text ? m->text : (m->target_id ? m->target_id : ""));
		if (m->amount_text)
			printf(" [%s]", m->amount_text);
		if (m->status_text)
			printf(" {%s}", m->status_text);
		for (size_t i = 0; i < m->num_emotes; i++)
			printf(" <emote %zu+%zu %s>", m->emotes[i].start, m->emotes[i].len, m->emotes[i].url);
		printf("\n");
	}
	fflush(stdout);
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "uso: chat_cli <twitch|kick|youtube|tiktok|starvios> <canal> [segundos] [--quiet]\n"
				"(Starvios: clave en la variable STARVIOS_KEY)\n");
		return 2;
	}
	tc_platform_t p = !strcmp(argv[1], "twitch") ? TC_TWITCH : !strcmp(argv[1], "kick") ? TC_KICK
		: !strcmp(argv[1], "youtube") ? TC_YOUTUBE : !strcmp(argv[1], "starvios") ? TC_STARVIOS : TC_TIKTOK;
	int secs = argc > 3 ? atoi(argv[3]) : 30;
	quiet = argc > 4 && !strcmp(argv[4], "--quiet");
	curl_global_init(CURL_GLOBAL_DEFAULT);
	t0 = os_gettime_ns();
	tc_conn_t *c = tc_conn_start(p, argv[2], getenv("STARVIOS_KEY"), on_msg, NULL);
	os_sleep_ms((uint32_t)secs * 1000);
	uint64_t ts = os_gettime_ns();
	tc_conn_stop(c);
	double stop_ms = (os_gettime_ns() - ts) / 1e6;
	printf("RESUMEN %s/%s: %ld chat, %ld avisos, %ld pagos, %ld borrados, %ld emotes, %ld con insignia; primer mensaje a %.1f s; parar %.2f ms\n",
	       argv[1], argv[2], n_chat, n_notice, n_paid, n_del, n_emotes, n_flags,
	       t_first ? (t_first - t0) / 1e9 : -1.0, stop_ms);
	os_sleep_ms(300);
	return 0;
}
