/* TotalChatron by DarthPoti - leer el chat en voz alta
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Usa las voces que ya trae el ordenador, sin descargar nada:
 * Windows: SAPI (las voces de Configuracion > Hora e idioma > Voz).
 * macOS: la orden "say". Linux: spd-say (speech-dispatcher) o espeak-ng.
 * Un hilo propio habla los mensajes de uno en uno; si el chat va mas rapido
 * que la voz, se saltan los mas viejos (nunca se acumula retraso). */
#include <obs-module.h>
#include <util/platform.h>
#include <util/threading.h>
#include <util/dstr.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "voice.h"
#include "hub.h"
#include "ui-core.h"
#include "config.h"

#define MAX_QUEUE 4

struct item {
	char *text;
	int rate, volume;
	char voice[128];
};

static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static os_event_t *wake;
static pthread_t th;
static bool running;
static volatile long quit;
static struct item queue[MAX_QUEUE];
static int qn;

/* ------------------------------------------------------------ Windows: SAPI */
#ifdef _WIN32
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <sapi.h>

static ISpVoice *sp;
static char cur_voice[128];

static wchar_t *wide(const char *s)
{
	int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
	wchar_t *w = bzalloc(sizeof(wchar_t) * (n > 0 ? n : 1));
	if (n > 0)
		MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
	return w;
}

static char *narrow(const wchar_t *w)
{
	int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
	char *s = bzalloc(n > 0 ? n : 1);
	if (n > 0)
		WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
	return s;
}

static const wchar_t *voices_key = L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices";

/* Recorre las voces instaladas; cb devuelve false para parar */
static void enum_voices(bool (*cb)(ISpObjectToken *tok, const char *name, void *data), void *data)
{
	ISpObjectTokenCategory *cat = NULL;
	if (FAILED(CoCreateInstance(&CLSID_SpObjectTokenCategory, NULL, CLSCTX_ALL, &IID_ISpObjectTokenCategory,
				    (void **)&cat)))
		return;
	IEnumSpObjectTokens *en = NULL;
	if (SUCCEEDED(ISpObjectTokenCategory_SetId(cat, voices_key, FALSE)) &&
	    SUCCEEDED(ISpObjectTokenCategory_EnumTokens(cat, NULL, NULL, &en))) {
		ISpObjectToken *tok = NULL;
		ULONG got = 0;
		while (IEnumSpObjectTokens_Next(en, 1, &tok, &got) == S_OK && got) {
			wchar_t *desc = NULL;
			bool go = true;
			if (SUCCEEDED(ISpObjectToken_GetStringValue(tok, NULL, &desc)) && desc) {
				char *name = narrow(desc);
				go = cb(tok, name, data);
				bfree(name);
				CoTaskMemFree(desc);
			}
			ISpObjectToken_Release(tok);
			if (!go)
				break;
		}
		IEnumSpObjectTokens_Release(en);
	}
	ISpObjectTokenCategory_Release(cat);
}

static bool pick_cb(ISpObjectToken *tok, const char *name, void *data)
{
	if (strcmp(name, (const char *)data) != 0)
		return true;
	ISpVoice_SetVoice(sp, tok);
	return false;
}

static void engine_init(void)
{
	CoInitializeEx(NULL, COINIT_MULTITHREADED);
	if (FAILED(CoCreateInstance(&CLSID_SpVoice, NULL, CLSCTX_ALL, &IID_ISpVoice, (void **)&sp)))
		sp = NULL;
	if (!sp)
		blog(LOG_WARNING, "[TotalChatron] voz: SAPI no disponible");
}

static void engine_speak(const struct item *it)
{
	if (!sp)
		return;
	if (strcmp(cur_voice, it->voice) != 0) {
		snprintf(cur_voice, sizeof(cur_voice), "%s", it->voice);
		if (it->voice[0])
			enum_voices(pick_cb, (void *)it->voice);
		else
			ISpVoice_SetVoice(sp, NULL); /* la de serie del sistema */
	}
	ISpVoice_SetRate(sp, it->rate);
	ISpVoice_SetVolume(sp, (USHORT)it->volume);
	wchar_t *w = wide(it->text);
	/* SPF_IS_NOT_XML: el chat no puede meter etiquetas de SAPI */
	ISpVoice_Speak(sp, w, SPF_ASYNC | SPF_IS_NOT_XML, NULL);
	bfree(w);
	/* esperar a que acabe, mirando si hay que parar */
	while (!os_atomic_load_long(&quit) && ISpVoice_WaitUntilDone(sp, 100) == S_FALSE)
		;
	if (os_atomic_load_long(&quit))
		ISpVoice_Speak(sp, NULL, SPF_PURGEBEFORESPEAK, NULL);
}

static void engine_free(void)
{
	if (sp) {
		ISpVoice_Release(sp);
		sp = NULL;
	}
	CoUninitialize();
}

struct list_ctx {
	int want, i;
	char *out;
	size_t n;
	bool found;
};

static bool list_cb(ISpObjectToken *tok, const char *name, void *data)
{
	(void)tok;
	struct list_ctx *c = data;
	if (c->i++ == c->want) {
		snprintf(c->out, c->n, "%s", name);
		c->found = true;
		return false;
	}
	return true;
}

static bool voice_at(int i, char *out, size_t n)
{
	/* hilo de la interfaz: Qt suele tener COM iniciado; si no, se inicia aqui */
	HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	struct list_ctx c = {i, 0, out, n, false};
	enum_voices(list_cb, &c);
	if (SUCCEEDED(hr))
		CoUninitialize();
	return c.found;
}

/* ------------------------------------------------------------ macOS / Linux: programa del sistema */
#else
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static const char *tool; /* "say", "spd-say", "espeak-ng" o "espeak" */
static volatile pid_t child;

static bool in_path(const char *name)
{
	const char *path = getenv("PATH");
	if (!path)
		path = "/usr/bin:/bin:/usr/local/bin";
	char *copy = bstrdup(path), *save = NULL;
	bool ok = false;
	for (char *d = strtok_r(copy, ":", &save); d && !ok; d = strtok_r(NULL, ":", &save)) {
		struct dstr p = {0};
		dstr_printf(&p, "%s/%s", d, name);
		ok = access(p.array, X_OK) == 0;
		dstr_free(&p);
	}
	bfree(copy);
	return ok;
}

static void engine_init(void)
{
#ifdef __APPLE__
	tool = "say";
#else
	tool = in_path("spd-say") ? "spd-say" : in_path("espeak-ng") ? "espeak-ng" : in_path("espeak") ? "espeak" : NULL;
	if (!tool)
		blog(LOG_WARNING, "[TotalChatron] voz: no hay spd-say ni espeak-ng (instala speech-dispatcher)");
#endif
}

static void engine_speak(const struct item *it)
{
	if (!tool)
		return;
	char rate[32], vol[32];
	const char *argv[16];
	int n = 0;
	struct dstr text = {0};
	argv[n++] = tool;
#ifdef __APPLE__
	/* palabras por minuto: 175 de serie, -10..10 -> 90..300 */
	snprintf(rate, sizeof(rate), "%d", 175 + it->rate * (it->rate < 0 ? 85 : 125) / 10);
	argv[n++] = "-r";
	argv[n++] = rate;
	if (it->voice[0]) {
		argv[n++] = "-v";
		argv[n++] = it->voice;
	}
	/* volumen con orden incrustada; "--" para que el chat no meta opciones */
	dstr_printf(&text, "[[volm %.2f]] %s", it->volume / 100.0, it->text);
	(void)vol;
#else
	if (!strcmp(tool, "spd-say")) {
		snprintf(rate, sizeof(rate), "%d", it->rate * 10);
		snprintf(vol, sizeof(vol), "%d", it->volume * 2 - 100);
		argv[n++] = "-w"; /* esperar a que acabe */
		argv[n++] = "-r";
		argv[n++] = rate;
		argv[n++] = "-i";
		argv[n++] = vol;
		if (it->voice[0]) {
			argv[n++] = "-y";
			argv[n++] = it->voice;
		}
	} else {
		snprintf(rate, sizeof(rate), "%d", 175 + it->rate * 10);
		snprintf(vol, sizeof(vol), "%d", it->volume * 2);
		argv[n++] = "-s";
		argv[n++] = rate;
		argv[n++] = "-a";
		argv[n++] = vol;
		if (it->voice[0]) {
			argv[n++] = "-v";
			argv[n++] = it->voice;
		}
	}
	dstr_copy(&text, it->text);
#endif
	argv[n++] = "--";
	argv[n++] = text.array ? text.array : "";
	argv[n] = NULL;
	pid_t pid;
	if (posix_spawnp(&pid, tool, NULL, NULL, (char *const *)argv, environ) == 0) {
		child = pid;
		int st;
		while (waitpid(pid, &st, 0) < 0 && !os_atomic_load_long(&quit))
			;
		child = 0;
	}
	dstr_free(&text);
}

static void engine_free(void)
{
}

static bool voice_at(int i, char *out, size_t n)
{
#ifdef __APPLE__
	/* "say -v ?" lista "Nombre   es_ES   # frase" */
	static char *list[256];
	static int count = -1;
	if (count < 0) {
		count = 0;
		FILE *f = popen("say -v '?' 2>/dev/null", "r");
		char line[512];
		while (f && fgets(line, sizeof(line), f) && count < 256) {
			char *hash = strstr(line, "  ");
			if (!hash)
				continue;
			*hash = 0;
			list[count++] = bstrdup(line);
		}
		if (f)
			pclose(f);
	}
	if (i < 0 || i >= count)
		return false;
	snprintf(out, n, "%s", list[i]);
	return true;
#else
	(void)i;
	(void)out;
	(void)n;
	return false; /* speech-dispatcher elige la voz del idioma */
#endif
}
#endif

/* ------------------------------------------------------------ cola */

static void *voice_thread(void *arg)
{
	(void)arg;
	os_set_thread_name("totalchatron-voz");
	engine_init();
	while (!os_atomic_load_long(&quit)) {
		struct item it = {0};
		pthread_mutex_lock(&mtx);
		if (qn) {
			it = queue[0];
			memmove(queue, queue + 1, sizeof(struct item) * (size_t)(qn - 1));
			qn--;
		}
		pthread_mutex_unlock(&mtx);
		if (!it.text) {
			os_event_timedwait(wake, 250);
			continue;
		}
		engine_speak(&it);
		bfree(it.text);
	}
	engine_free();
	return NULL;
}

static void say(const char *text, int rate, int volume)
{
	if (!running || !text || !*text)
		return;
	struct tc_config c;
	tc_config_get(&c);
	pthread_mutex_lock(&mtx);
	if (qn == MAX_QUEUE) { /* va con retraso: fuera el mas viejo */
		bfree(queue[0].text);
		memmove(queue, queue + 1, sizeof(struct item) * (MAX_QUEUE - 1));
		qn--;
	}
	struct item *it = &queue[qn++];
	/* mensajes larguisimos: se corta para no tapar el directo */
	it->text = bstrdup_n(text, strlen(text) > 300 ? 300 : strlen(text));
	it->rate = rate;
	it->volume = volume;
	snprintf(it->voice, sizeof(it->voice), "%s", c.voice);
	pthread_mutex_unlock(&mtx);
	os_event_signal(wake);
}

void tc_voice_init(void)
{
	if (running)
		return;
	os_event_init(&wake, OS_EVENT_TYPE_AUTO);
	os_atomic_set_long(&quit, 0);
	running = pthread_create(&th, NULL, voice_thread, NULL) == 0;
	tc_hub_voice_say = running ? say : NULL;
	tc_ui_voice_at = voice_at;
}

void tc_voice_shutdown(void)
{
	if (!running)
		return;
	tc_hub_voice_say = NULL;
	os_atomic_set_long(&quit, 1);
	os_event_signal(wake);
#ifndef _WIN32
	if (child > 0)
		kill(child, SIGTERM); /* corta la frase en curso */
#endif
	pthread_join(th, NULL);
	running = false;
	for (int i = 0; i < qn; i++)
		bfree(queue[i].text);
	qn = 0;
	os_event_destroy(wake);
}
