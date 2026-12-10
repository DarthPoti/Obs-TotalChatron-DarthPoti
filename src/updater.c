/*
 * TotalChatron by DarthPoti - multichat nativo para OBS
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Actualizador integrado: al abrir OBS (o desde Herramientas) consulta la
 * ultima version publicada en GitHub Releases. Si hay una nueva, lo avisa y
 * permite descargar el instalador, comprobar su huella SHA-256 y ejecutarlo.
 * El instalador pide cerrar OBS antes de sustituir los archivos.
 */
#include "updater.h"
#include "version.h"
#include "ui-core.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

/* Compara versiones tipo "1.2.3" o "1.2.3-beta.4" (acepta "v" delante).
 * Una version final es mayor que sus betas: 1.0.0 > 1.0.0-beta.2. */
int tc_version_compare(const char *a, const char *b)
{
	while (*a && !isdigit((unsigned char)*a))
		a++;
	while (*b && !isdigit((unsigned char)*b))
		b++;
	for (int i = 0; i < 3; i++) {
		long x = strtol(a, (char **)&a, 10);
		long y = strtol(b, (char **)&b, 10);
		if (x != y)
			return x < y ? -1 : 1;
		if (*a == '.')
			a++;
		if (*b == '.')
			b++;
	}
	/* sufijo de prelanzamiento */
	bool pa = *a == '-', pb = *b == '-';
	if (!pa && !pb)
		return 0;
	if (!pa)
		return 1;
	if (!pb)
		return -1;
	/* misma etiqueta (beta, rc...): comparar el numero final */
	const char *na = a, *nb = b;
	while (*na && !isdigit((unsigned char)*na))
		na++;
	while (*nb && !isdigit((unsigned char)*nb))
		nb++;
	int c = strncmp(a, b, (size_t)(na - a) < (size_t)(nb - b) ? (size_t)(na - a) : (size_t)(nb - b));
	if (c)
		return c < 0 ? -1 : 1;
	long x = strtol(na, NULL, 10), y = strtol(nb, NULL, 10);
	return x == y ? 0 : (x < y ? -1 : 1);
}

bool tc_is_prerelease(const char *v)
{
	return strchr(v, '-') != NULL;
}

#if defined(_WIN32) || defined(TC_UPDATER_POSIX)
#include <obs-module.h>
#include <util/dstr.h>
/* Elige, de la lista de versiones publicadas, la mas alta que le toca a
 * esta instalacion: las betas reciben betas y finales; las finales, solo
 * finales. Devuelve el objeto (hay que liberarlo) o NULL. */
static obs_data_t *pick_release(const char *json_array)
{
	struct dstr w = {0};
	obs_data_t *root, *best = NULL;
	obs_data_array_t *arr;
	bool beta = tc_is_prerelease(TC_VERSION);

	dstr_printf(&w, "{\"r\":%s}", json_array);
	root = obs_data_create_from_json(w.array);
	dstr_free(&w);
	if (!root)
		return NULL;
	arr = obs_data_get_array(root, "r");
	for (size_t i = 0; arr && i < obs_data_array_count(arr); i++) {
		obs_data_t *r = obs_data_array_item(arr, i);
		const char *tag = obs_data_get_string(r, "tag_name");
		bool skip = obs_data_get_bool(r, "draft") || !tag[0] ||
			    (!beta && obs_data_get_bool(r, "prerelease"));
		if (!skip && (!best || tc_version_compare(
					       tag, obs_data_get_string(best, "tag_name")) > 0)) {
			obs_data_release(best);
			best = r;
		} else {
			obs_data_release(r);
		}
	}
	obs_data_array_release(arr);
	obs_data_release(root);
	return best;
}
#define RELEASES_API "https://api.github.com/repos/" TC_REPO "/releases?per_page=30"
#endif

#ifdef _WIN32
#include <obs-module.h>
#include <obs-frontend-api.h>
#include "qtbridge.h"
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <util/threading.h>
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>

#define T_(s) obs_module_text(s)
#define MAX_DOWNLOAD (200 * 1024 * 1024)

static pthread_t upd_thread;
static volatile bool upd_running = false;
/* OBS se esta cerrando: los hilos no muestran nada mas */
static volatile bool upd_closing = false;
static bool upd_thread_valid = false;
static pthread_mutex_t upd_mtx = PTHREAD_MUTEX_INITIALIZER;

/* ---------- utilidades ---------- */

static wchar_t *to_wide(const char *s)
{
	int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
	wchar_t *w = bmalloc(sizeof(wchar_t) * (n > 0 ? n : 1));
	if (n <= 0 || !MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n))
		w[0] = 0;
	return w;
}

static int msg_box(const char *text, UINT flags)
{
	wchar_t *wt = to_wide(text);
	wchar_t *wc = to_wide("TotalChatron by DarthPoti");
	int r = MessageBoxW(NULL, wt, wc, flags | MB_TOPMOST | MB_SETFOREGROUND);
	bfree(wt);
	bfree(wc);
	return r;
}

/* Descarga una URL https. Devuelve los datos (terminados en 0) o NULL. */
static char *http_get(const char *url, size_t *out_len)
{
	URL_COMPONENTS uc;
	wchar_t host[256], path[2048];
	wchar_t *wurl = to_wide(url);
	HINTERNET ses = NULL, con = NULL, req = NULL;
	char *buf = NULL;
	size_t len = 0, cap = 0;
	DWORD status = 0, sz = sizeof(status);
	bool ok = false;

	memset(&uc, 0, sizeof(uc));
	uc.dwStructSize = sizeof(uc);
	uc.lpszHostName = host;
	uc.dwHostNameLength = 256;
	uc.lpszUrlPath = path;
	uc.dwUrlPathLength = 2048;
	if (!WinHttpCrackUrl(wurl, 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS)
		goto fin;

	ses = WinHttpOpen(L"TotalChatron-Updater",
			  WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
			  WINHTTP_NO_PROXY_BYPASS, 0);
	if (!ses)
		goto fin;
	WinHttpSetTimeouts(ses, 10000, 10000, 15000, 30000);
	con = WinHttpConnect(ses, host, uc.nPort, 0);
	if (!con)
		goto fin;
	req = WinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER,
				 WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
	if (!req)
		goto fin;
	WinHttpAddRequestHeaders(req, L"Accept: application/vnd.github+json, */*\r\n",
				 (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
	if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
				WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
	    !WinHttpReceiveResponse(req, NULL))
		goto fin;
	WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			    WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz,
			    WINHTTP_NO_HEADER_INDEX);
	if (status != 200)
		goto fin;
	for (;;) {
		DWORD avail = 0, got = 0;
		if (!WinHttpQueryDataAvailable(req, &avail))
			goto fin;
		if (!avail)
			break;
		if (len + avail + 1 > cap) {
			cap = (len + avail + 1) * 2;
			if (cap > MAX_DOWNLOAD)
				goto fin;
			buf = brealloc(buf, cap);
		}
		if (!WinHttpReadData(req, buf + len, avail, &got))
			goto fin;
		len += got;
	}
	if (!buf)
		buf = bzalloc(1);
	buf[len] = 0;
	ok = true;
fin:
	if (req)
		WinHttpCloseHandle(req);
	if (con)
		WinHttpCloseHandle(con);
	if (ses)
		WinHttpCloseHandle(ses);
	bfree(wurl);
	if (!ok) {
		bfree(buf);
		return NULL;
	}
	if (out_len)
		*out_len = len;
	return buf;
}

static bool sha256_hex(const char *data, size_t len, char out[65])
{
	BCRYPT_ALG_HANDLE alg = NULL;
	BCRYPT_HASH_HANDLE h = NULL;
	UCHAR digest[32];
	bool ok = false;
	if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) != 0)
		return false;
	if (BCryptCreateHash(alg, &h, NULL, 0, NULL, 0, 0) == 0 &&
	    BCryptHashData(h, (PUCHAR)data, (ULONG)len, 0) == 0 &&
	    BCryptFinishHash(h, digest, 32, 0) == 0) {
		for (int i = 0; i < 32; i++)
			sprintf(out + i * 2, "%02x", digest[i]);
		out[64] = 0;
		ok = true;
	}
	if (h)
		BCryptDestroyHash(h);
	BCryptCloseAlgorithmProvider(alg, 0);
	return ok;
}

/* ---------- ajustes del actualizador ---------- */

static obs_data_t *load_cfg(void)
{
	char *path = obs_module_config_path("actualizaciones.json");
	obs_data_t *d = path ? obs_data_create_from_json_file_safe(path, "bak") : NULL;
	bfree(path);
	if (!d)
		d = obs_data_create();
	obs_data_set_default_bool(d, "comprobar_al_iniciar", true);
	return d;
}

static void save_cfg(obs_data_t *d)
{
	char *dir = obs_module_config_path("");
	char *path = obs_module_config_path("actualizaciones.json");
	if (dir)
		os_mkdirs(dir);
	if (path)
		obs_data_save_json_safe(d, path, "tmp", "bak");
	bfree(dir);
	bfree(path);
}

/* ---------- comprobacion ---------- */

struct release {
	char version[32];
	char notes[700];
	char installer_url[1024];
	char installer_name[256];
	char sums_url[1024];
};

static bool fetch_latest(struct release *rel)
{
	char *json = http_get(RELEASES_API, NULL);
	obs_data_t *d;
	obs_data_array_t *assets;
	bool ok = false;
	if (!json)
		return false;
	d = pick_release(json);
	bfree(json);
	if (!d)
		return false;
	memset(rel, 0, sizeof(*rel));
	snprintf(rel->version, sizeof(rel->version), "%s",
		 obs_data_get_string(d, "tag_name"));
	snprintf(rel->notes, sizeof(rel->notes), "%s",
		 obs_data_get_string(d, "body"));
	if (strlen(rel->notes) >= sizeof(rel->notes) - 1)
		strcpy(rel->notes + sizeof(rel->notes) - 5, "...");
	assets = obs_data_get_array(d, "assets");
	for (size_t i = 0; assets && i < obs_data_array_count(assets); i++) {
		obs_data_t *a = obs_data_array_item(assets, i);
		const char *name = obs_data_get_string(a, "name");
		const char *url = obs_data_get_string(a, "browser_download_url");
		size_t nl = strlen(name);
		if (nl >= 15 && strcmp(name + nl - 15, "-instalador.exe") == 0) {
			snprintf(rel->installer_url, sizeof(rel->installer_url), "%s", url);
			snprintf(rel->installer_name, sizeof(rel->installer_name), "%s", name);
		} else if (strcmp(name, "SHA256SUMS.txt") == 0) {
			snprintf(rel->sums_url, sizeof(rel->sums_url), "%s", url);
		}
		obs_data_release(a);
	}
	obs_data_array_release(assets);
	obs_data_release(d);
	ok = rel->version[0] && rel->installer_url[0] && rel->sums_url[0];
	return ok;
}

static void install(const struct release *rel)
{
	size_t len = 0;
	char *sums, *exe;
	char hash[65], *line;
	bool verified = false;
	struct dstr path = {0}, msg = {0};
	wchar_t tmp[MAX_PATH];

	sums = http_get(rel->sums_url, NULL);
	exe = sums ? http_get(rel->installer_url, &len) : NULL;
	if (!sums || !exe) {
		msg_box(T_("Update.ErrorDescarga"), MB_ICONERROR | MB_OK);
		goto fin;
	}
	/* SHA256SUMS.txt: "<hash>  <archivo>" por linea */
	if (sha256_hex(exe, len, hash)) {
		for (line = sums; line && *line;) {
			char *nl = strchr(line, '\n');
			if (nl)
				*nl = 0;
			if (strlen(line) > 66 && _strnicmp(line, hash, 64) == 0 &&
			    strstr(line + 64, rel->installer_name))
				verified = true;
			line = nl ? nl + 1 : NULL;
		}
	}
	if (!verified) {
		msg_box(T_("Update.ErrorHuella"), MB_ICONERROR | MB_OK);
		goto fin;
	}
	GetTempPathW(MAX_PATH, tmp);
	{
		char t8[MAX_PATH * 3];
		WideCharToMultiByte(CP_UTF8, 0, tmp, -1, t8, sizeof(t8), NULL, NULL);
		dstr_printf(&path, "%s%s", t8, rel->installer_name);
	}
	{
		wchar_t *wp = to_wide(path.array);
		HANDLE f = CreateFileW(wp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
				       FILE_ATTRIBUTE_NORMAL, NULL);
		DWORD written = 0;
		bool wok = f != INVALID_HANDLE_VALUE &&
			   WriteFile(f, exe, (DWORD)len, &written, NULL) &&
			   written == len;
		if (f != INVALID_HANDLE_VALUE)
			CloseHandle(f);
		if (!wok) {
			msg_box(T_("Update.ErrorDescarga"), MB_ICONERROR | MB_OK);
			bfree(wp);
			goto fin;
		}
		msg_box(T_("Update.Listo"), MB_ICONINFORMATION | MB_OK);
		/* el instalador pide permisos y espera a que se cierre OBS */
		ShellExecuteW(NULL, L"open", wp, L"/ACTUALIZAR", NULL, SW_SHOWNORMAL);
		bfree(wp);
		blog(LOG_INFO, "[TotalChatron] instalador %s verificado y abierto",
		     rel->installer_name);
	}
fin:
	bfree(sums);
	bfree(exe);
	dstr_free(&path);
	dstr_free(&msg);
}

static void *check_thread(void *param)
{
	bool manual = param != NULL;
	struct release rel;
	obs_data_t *cfg = load_cfg();

	os_set_thread_name("totalchatron-actualizador");
	bool got = fetch_latest(&rel);
	if (upd_closing)
		goto fin;
	if (!got) {
		blog(LOG_INFO, "[TotalChatron] no se pudo consultar si hay version nueva");
		if (manual)
			msg_box(T_("Update.ErrorConsulta"), MB_ICONWARNING | MB_OK);
		goto fin;
	}
	if (tc_version_compare(rel.version, TC_VERSION) <= 0) {
		blog(LOG_INFO, "[TotalChatron] version al dia (%s)", TC_VERSION);
		if (manual)
			msg_box(T_("Update.AlDia"), MB_ICONINFORMATION | MB_OK);
		goto fin;
	}
	if (!manual && strcmp(obs_data_get_string(cfg, "omitir_version"),
			      rel.version) == 0)
		goto fin;

	{
		struct dstr m = {0};
		dstr_printf(&m, T_("Update.Hay"), rel.version, TC_VERSION);
		if (rel.notes[0]) {
			dstr_cat(&m, "\n\n");
			dstr_cat(&m, T_("Update.Novedades"));
			dstr_cat(&m, "\n");
			dstr_cat(&m, rel.notes);
		}
		dstr_cat(&m, "\n\n");
		dstr_cat(&m, T_("Update.Opciones"));
		int r = msg_box(m.array, MB_ICONQUESTION | MB_YESNOCANCEL);
		dstr_free(&m);
		if (r == IDYES) {
			install(&rel);
		} else if (r == IDCANCEL) {
			obs_data_set_string(cfg, "omitir_version", rel.version);
			save_cfg(cfg);
		}
	}
fin:
	obs_data_release(cfg);
	pthread_mutex_lock(&upd_mtx);
	upd_running = false;
	pthread_mutex_unlock(&upd_mtx);
	return NULL;
}

static void start_check(bool manual)
{
	pthread_mutex_lock(&upd_mtx);
	if (upd_running) {
		pthread_mutex_unlock(&upd_mtx);
		return;
	}
	if (upd_thread_valid)
		pthread_join(upd_thread, NULL);
	upd_running = true;
	upd_thread_valid = pthread_create(&upd_thread, NULL, check_thread,
					  manual ? (void *)1 : NULL) == 0;
	if (!upd_thread_valid)
		upd_running = false;
	pthread_mutex_unlock(&upd_mtx);
}

static void menu_check(void *data)
{
	UNUSED_PARAMETER(data);
	start_check(true);
}

static void menu_toggle_auto(void *data)
{
	obs_data_t *cfg = load_cfg();
	bool on = !obs_data_get_bool(cfg, "comprobar_al_iniciar");
	UNUSED_PARAMETER(data);
	obs_data_set_bool(cfg, "comprobar_al_iniciar", on);
	save_cfg(cfg);
	obs_data_release(cfg);
	msg_box(on ? T_("Update.AutoOn") : T_("Update.AutoOff"),
		MB_ICONINFORMATION | MB_OK);
}

static void on_frontend_event(enum obs_frontend_event ev, void *data)
{
	UNUSED_PARAMETER(data);
	if (ev == OBS_FRONTEND_EVENT_EXIT)
		upd_closing = true;
	if (ev == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		obs_data_t *cfg = load_cfg();
		if (obs_data_get_bool(cfg, "comprobar_al_iniciar"))
			start_check(false);
		obs_data_release(cfg);
	}
}

static void ui_check(void)
{
	start_check(true);
}

void tc_updater_init(void)
{
	tc_ui_check_updates = ui_check;
	tc_menu_add(T_("Menu.Sub.Buscar"), T_("Menu.Buscar"), -1, menu_check, NULL);
	tc_menu_add(T_("Menu.Sub.Auto"), T_("Menu.Auto"), -1, menu_toggle_auto, NULL);
	obs_frontend_add_event_callback(on_frontend_event, NULL);
}

void tc_updater_shutdown(void)
{
	upd_closing = true;
	obs_frontend_remove_event_callback(on_frontend_event, NULL);
	pthread_mutex_lock(&upd_mtx);
	bool valid = upd_thread_valid;
	upd_thread_valid = false;
	pthread_mutex_unlock(&upd_mtx);
	/* no se espera al hilo si hay un aviso abierto: se separa */
	if (valid)
		pthread_detach(upd_thread);
}

#elif defined(TC_UPDATER_POSIX)
/* macOS y Linux: aviso con dialogo del sistema y enlace a la pagina de
 * descarga (alli no se puede sustituir el plugin automaticamente con
 * seguridad: depende de como se instalo OBS). */
#include <obs-module.h>
#include <obs-frontend-api.h>
#include "qtbridge.h"
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <util/threading.h>
#include <curl/curl.h>
#include <sys/wait.h>
#include <unistd.h>

#define T_(s) obs_module_text(s)
#define RELEASES_URL "https://github.com/" TC_REPO "/releases"

static pthread_t upd_thread;
static volatile bool upd_running = false;
/* OBS se esta cerrando: los hilos no muestran nada mas */
static volatile bool upd_closing = false;
static bool upd_thread_valid = false;
static pthread_mutex_t upd_mtx = PTHREAD_MUTEX_INITIALIZER;

enum { RES_YES, RES_NO, RES_SKIP, RES_OK };

struct membuf {
	char *data;
	size_t len;
};

static size_t on_data(void *ptr, size_t size, size_t n, void *user)
{
	struct membuf *m = user;
	size_t add = size * n;
	if (m->len + add > 4 * 1024 * 1024)
		return 0;
	m->data = brealloc(m->data, m->len + add + 1);
	memcpy(m->data + m->len, ptr, add);
	m->len += add;
	m->data[m->len] = 0;
	return add;
}

static char *http_get(const char *url)
{
	struct membuf m = {0};
	long code = 0;
	CURL *c = curl_easy_init();
	if (!c)
		return NULL;
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_USERAGENT, "TotalChatron-Updater");
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 20L);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &m);
	CURLcode r = curl_easy_perform(c);
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
	curl_easy_cleanup(c);
	if (r != CURLE_OK || code != 200) {
		bfree(m.data);
		return NULL;
	}
	return m.data;
}

/* Ejecuta un programa sin pasar por la shell. Devuelve su codigo de salida
 * o -1 si no se pudo ejecutar. */
static int run_argv(char *const argv[])
{
	pid_t pid = fork();
	int st = 0;
	if (pid < 0)
		return -1;
	if (pid == 0) {
		execvp(argv[0], argv);
		_exit(127);
	}
	if (waitpid(pid, &st, 0) < 0 || !WIFEXITED(st))
		return -1;
	return WEXITSTATUS(st) == 127 ? -1 : WEXITSTATUS(st);
}

/* El texto solo lleva cadenas propias y numeros de version (sin notas de
 * la version), asi que no hay contenido externo en el dialogo. */
static int dialog(const char *text, bool question)
{
#ifdef __APPLE__
	struct dstr script = {0};
	struct dstr esc = {0};
	dstr_copy(&esc, text);
	dstr_replace(&esc, "\\", "\\\\");
	dstr_replace(&esc, "\"", "\\\"");
	if (question)
		dstr_printf(&script,
			    "button returned of (display dialog \"%s\" with title "
			    "\"TotalChatron by DarthPoti\" buttons {\"%s\", \"%s\", \"%s\"} "
			    "default button 3)",
			    esc.array, T_("Update.BotonOmitir"), T_("Update.BotonLuego"),
			    T_("Update.BotonDescargar"));
	else
		dstr_printf(&script,
			    "display dialog \"%s\" with title \"TotalChatron by DarthPoti\" "
			    "buttons {\"OK\"} default button 1",
			    esc.array);
	char *argv[] = {"osascript", "-e", script.array, NULL};
	/* osascript escribe el boton pulsado; aqui basta con su codigo */
	int r;
	if (question) {
		int fd[2];
		char out[128] = {0};
		r = RES_NO;
		if (pipe(fd) == 0) {
			pid_t pid = fork();
			if (pid == 0) {
				dup2(fd[1], 1);
				close(fd[0]);
				execvp(argv[0], argv);
				_exit(127);
			}
			close(fd[1]);
			if (pid > 0) {
				ssize_t n = read(fd[0], out, sizeof(out) - 1);
				(void)n;
				waitpid(pid, NULL, 0);
			}
			close(fd[0]);
			if (strstr(out, T_("Update.BotonDescargar")))
				r = RES_YES;
			else if (strstr(out, T_("Update.BotonOmitir")))
				r = RES_SKIP;
		}
	} else {
		run_argv(argv);
		r = RES_OK;
	}
	dstr_free(&script);
	dstr_free(&esc);
	return r;
#else
	if (question) {
		struct dstr t = {0};
		dstr_printf(&t, "--text=%s", text);
		char ok[128], no[128], skip[128];
		snprintf(ok, sizeof(ok), "--ok-label=%s", T_("Update.BotonDescargar"));
		snprintf(no, sizeof(no), "--cancel-label=%s", T_("Update.BotonLuego"));
		snprintf(skip, sizeof(skip), "--extra-button=%s", T_("Update.BotonOmitir"));
		char *argv[] = {"zenity", "--question", "--no-markup",
				"--title=TotalChatron by DarthPoti", t.array, ok, no, skip,
				NULL};
		int fd[2];
		char out[128] = {0};
		int r = RES_NO, code = -1;
		if (pipe(fd) == 0) {
			pid_t pid = fork();
			if (pid == 0) {
				dup2(fd[1], 1);
				close(fd[0]);
				execvp(argv[0], argv);
				_exit(127);
			}
			close(fd[1]);
			if (pid > 0) {
				int st = 0;
				ssize_t n = read(fd[0], out, sizeof(out) - 1);
				(void)n;
				waitpid(pid, &st, 0);
				code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
			}
			close(fd[0]);
		}
		dstr_free(&t);
		if (code == 0)
			r = RES_YES;
		else if (strstr(out, T_("Update.BotonOmitir")))
			r = RES_SKIP;
		else if (code == 127 || code < 0) {
			blog(LOG_INFO, "[TotalChatron] %s (%s)", text, RELEASES_URL);
			r = RES_NO;
		}
		return r;
	} else {
		struct dstr t = {0};
		dstr_printf(&t, "--text=%s", text);
		char *argv[] = {"zenity", "--info", "--no-markup",
				"--title=TotalChatron by DarthPoti", t.array, NULL};
		if (run_argv(argv) < 0)
			blog(LOG_INFO, "[TotalChatron] %s", text);
		dstr_free(&t);
		return RES_OK;
	}
#endif
}

static void open_url(const char *url)
{
#ifdef __APPLE__
	char *argv[] = {"open", (char *)url, NULL};
#else
	char *argv[] = {"xdg-open", (char *)url, NULL};
#endif
	if (fork() == 0) {
		execvp(argv[0], argv);
		_exit(127);
	}
}

static obs_data_t *load_cfg(void)
{
	char *path = obs_module_config_path("actualizaciones.json");
	obs_data_t *d = path ? obs_data_create_from_json_file_safe(path, "bak") : NULL;
	bfree(path);
	if (!d)
		d = obs_data_create();
	obs_data_set_default_bool(d, "comprobar_al_iniciar", true);
	return d;
}

static void save_cfg(obs_data_t *d)
{
	char *dir = obs_module_config_path("");
	char *path = obs_module_config_path("actualizaciones.json");
	if (dir)
		os_mkdirs(dir);
	if (path)
		obs_data_save_json_safe(d, path, "tmp", "bak");
	bfree(dir);
	bfree(path);
}

static void *check_thread(void *param)
{
	bool manual = param != NULL;
	obs_data_t *cfg = load_cfg();
	char *json = http_get(RELEASES_API);
	obs_data_t *d = json ? pick_release(json) : NULL;
	char version[32] = {0};

	os_set_thread_name("totalchatron-actualizador");
	bfree(json);
	if (d)
		snprintf(version, sizeof(version), "%s",
			 obs_data_get_string(d, "tag_name"));
	char page[512] = RELEASES_URL;
	if (d && obs_data_get_string(d, "html_url")[0])
		snprintf(page, sizeof(page), "%s", obs_data_get_string(d, "html_url"));
	obs_data_release(d);

	if (upd_closing) {
		/* OBS se esta cerrando: nada de ventanas */
	} else if (!version[0]) {
		if (manual)
			dialog(T_("Update.ErrorConsulta"), false);
	} else if (tc_version_compare(version, TC_VERSION) <= 0) {
		if (manual)
			dialog(T_("Update.AlDia"), false);
	} else if (manual ||
		   strcmp(obs_data_get_string(cfg, "omitir_version"), version) != 0) {
		struct dstr m = {0};
		dstr_printf(&m, T_("Update.Hay"), version, TC_VERSION);
		dstr_cat(&m, "\n\n");
		dstr_cat(&m, T_("Update.OpcionesWeb"));
		int r = dialog(m.array, true);
		dstr_free(&m);
		if (r == RES_YES) {
			open_url(page);
		} else if (r == RES_SKIP) {
			obs_data_set_string(cfg, "omitir_version", version);
			save_cfg(cfg);
		}
	}
	obs_data_release(cfg);
	pthread_mutex_lock(&upd_mtx);
	upd_running = false;
	pthread_mutex_unlock(&upd_mtx);
	return NULL;
}

static void start_check(bool manual)
{
	pthread_mutex_lock(&upd_mtx);
	if (upd_running) {
		pthread_mutex_unlock(&upd_mtx);
		return;
	}
	if (upd_thread_valid)
		pthread_join(upd_thread, NULL);
	upd_running = true;
	upd_thread_valid = pthread_create(&upd_thread, NULL, check_thread,
					  manual ? (void *)1 : NULL) == 0;
	if (!upd_thread_valid)
		upd_running = false;
	pthread_mutex_unlock(&upd_mtx);
}

static void menu_check(void *data)
{
	UNUSED_PARAMETER(data);
	start_check(true);
}

static void menu_toggle_auto(void *data)
{
	obs_data_t *cfg = load_cfg();
	bool on = !obs_data_get_bool(cfg, "comprobar_al_iniciar");
	UNUSED_PARAMETER(data);
	obs_data_set_bool(cfg, "comprobar_al_iniciar", on);
	save_cfg(cfg);
	obs_data_release(cfg);
	blog(LOG_INFO, "[TotalChatron] %s", on ? T_("Update.AutoOn") : T_("Update.AutoOff"));
}

static void on_frontend_event(enum obs_frontend_event ev, void *data)
{
	UNUSED_PARAMETER(data);
	if (ev == OBS_FRONTEND_EVENT_EXIT)
		upd_closing = true;
	if (ev == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		obs_data_t *cfg = load_cfg();
		if (obs_data_get_bool(cfg, "comprobar_al_iniciar"))
			start_check(false);
		obs_data_release(cfg);
	}
}

static void ui_check(void)
{
	start_check(true);
}

void tc_updater_init(void)
{
	tc_ui_check_updates = ui_check;
	tc_menu_add(T_("Menu.Sub.Buscar"), T_("Menu.Buscar"), -1, menu_check, NULL);
	tc_menu_add(T_("Menu.Sub.Auto"), T_("Menu.Auto"), -1, menu_toggle_auto, NULL);
	obs_frontend_add_event_callback(on_frontend_event, NULL);
}

void tc_updater_shutdown(void)
{
	upd_closing = true;
	obs_frontend_remove_event_callback(on_frontend_event, NULL);
	pthread_mutex_lock(&upd_mtx);
	bool valid = upd_thread_valid;
	upd_thread_valid = false;
	pthread_mutex_unlock(&upd_mtx);
	if (valid)
		pthread_detach(upd_thread);
}

#else /* otros sistemas: el actualizador solo existe en Windows */
void tc_updater_init(void) {}
void tc_updater_shutdown(void) {}
#endif
