/* TotalChatron by DarthPoti - cliente WebSocket minimo (wss:// y ws://)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "ws.h"
#include "version.h"
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/threading.h>
#include <util/platform.h>

#define WS_MAX_MSG (4 * 1024 * 1024)

static void set_err(char *err, size_t n, const char *m)
{
	if (err && n)
		snprintf(err, n, "%s", m);
}

tc_ws_t *tc_ws_connect_ex(const char *url, const char *headers, char *err, size_t errlen);

tc_ws_t *tc_ws_connect(const char *url, char *err, size_t errlen)
{
	return tc_ws_connect_ex(url, NULL, err, errlen);
}

#ifdef _WIN32
/* ------------------------------------------------------------ Windows */
#include <windows.h>
#include <winhttp.h>

struct tc_ws {
	HINTERNET ses, con, req, sock;
	volatile long aborted;
	struct dstr frag;
};

tc_ws_t *tc_ws_connect_ex(const char *url, const char *headers, char *err, size_t errlen)
{
	wchar_t wurl[1024], host[256], path[768];
	if (!MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 1024)) {
		set_err(err, errlen, "URL no valida");
		return NULL;
	}
	/* WinHttpCrackUrl no entiende wss://: lo cambiamos por https:// */
	bool tls = wcsncmp(wurl, L"wss://", 6) == 0;
	wchar_t tmp[1024];
	swprintf(tmp, 1024, L"%ls%ls", tls ? L"https://" : L"http://", wcsstr(wurl, L"://") + 3);
	URL_COMPONENTS uc = {sizeof(uc)};
	uc.lpszHostName = host;
	uc.dwHostNameLength = 256;
	uc.lpszUrlPath = path;
	uc.dwUrlPathLength = 768;
	if (!WinHttpCrackUrl(tmp, 0, 0, &uc)) {
		set_err(err, errlen, "URL no valida");
		return NULL;
	}
	tc_ws_t *ws = bzalloc(sizeof(*ws));
	ws->ses = WinHttpOpen(TC_USER_AGENT_W, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
			      WINHTTP_NO_PROXY_BYPASS, 0);
	if (!ws->ses)
		goto fail;
	WinHttpSetTimeouts(ws->ses, 10000, 10000, 15000, 15000);
	ws->con = WinHttpConnect(ws->ses, host, uc.nPort, 0);
	if (!ws->con)
		goto fail;
	ws->req = WinHttpOpenRequest(ws->con, L"GET", uc.dwUrlPathLength ? path : L"/", NULL, WINHTTP_NO_REFERER,
				     WINHTTP_DEFAULT_ACCEPT_TYPES, tls ? WINHTTP_FLAG_SECURE : 0);
	if (!ws->req)
		goto fail;
	if (!WinHttpSetOption(ws->req, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, NULL, 0))
		goto fail;
	wchar_t whdr[4096] = L"";
	if (headers && *headers)
		MultiByteToWideChar(CP_UTF8, 0, headers, -1, whdr, 4096);
	if (!WinHttpSendRequest(ws->req, whdr[0] ? whdr : WINHTTP_NO_ADDITIONAL_HEADERS, whdr[0] ? (DWORD)-1L : 0,
				NULL, 0, 0, 0) ||
	    !WinHttpReceiveResponse(ws->req, NULL))
		goto fail;
	DWORD code = 0, sz = sizeof(code);
	WinHttpQueryHeaders(ws->req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &sz, NULL);
	if (code != 101)
		goto fail;
	ws->sock = WinHttpWebSocketCompleteUpgrade(ws->req, 0);
	if (!ws->sock)
		goto fail;
	WinHttpCloseHandle(ws->req);
	ws->req = NULL;
	return ws;
fail:
	set_err(err, errlen, "no se pudo conectar (WinHTTP)");
	tc_ws_close(ws);
	return NULL;
}

/* WinHTTP no tiene espera con limite por llamada: el tiempo de recepcion del
 * socket (WINHTTP_OPTION_RECEIVE_TIMEOUT) hace de limite. */
int tc_ws_recv(tc_ws_t *ws, char **msg, size_t *len, int timeout_ms)
{
	DWORD to = (DWORD)timeout_ms;
	WinHttpSetOption(ws->sock, WINHTTP_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to));
	for (;;) {
		if (ws->aborted)
			return -1;
		char buf[8192];
		DWORD got = 0;
		WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
		DWORD r = WinHttpWebSocketReceive(ws->sock, buf, sizeof(buf), &got, &type);
		if (r == ERROR_WINHTTP_TIMEOUT)
			return ws->aborted ? -1 : 0;
		if (r != NO_ERROR || type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE)
			return -1;
		if (ws->frag.len + got > WS_MAX_MSG)
			return -1;
		dstr_ncat(&ws->frag, buf, got);
		if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE ||
		    type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
			if (len)
				*len = ws->frag.len;
			*msg = ws->frag.array ? ws->frag.array : bstrdup("");
			ws->frag.array = NULL;
			ws->frag.len = ws->frag.capacity = 0;
			return 1;
		}
	}
}

bool tc_ws_send_text(tc_ws_t *ws, const char *text)
{
	return WinHttpWebSocketSend(ws->sock, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (PVOID)text,
				    (DWORD)strlen(text)) == NO_ERROR;
}

bool tc_ws_send_binary(tc_ws_t *ws, const void *data, size_t len)
{
	return WinHttpWebSocketSend(ws->sock, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE, (PVOID)data,
				    (DWORD)len) == NO_ERROR;
}

void tc_ws_abort(tc_ws_t *ws)
{
	if (!ws)
		return;
	os_atomic_set_long(&ws->aborted, 1);
	/* Cerrar el socket desbloquea WinHttpWebSocketReceive en el otro hilo */
	if (ws->sock)
		WinHttpWebSocketShutdown(ws->sock, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, NULL, 0);
}

void tc_ws_close(tc_ws_t *ws)
{
	if (!ws)
		return;
	if (ws->sock) {
		WinHttpWebSocketClose(ws->sock, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, NULL, 0);
		WinHttpCloseHandle(ws->sock);
	}
	if (ws->req)
		WinHttpCloseHandle(ws->req);
	if (ws->con)
		WinHttpCloseHandle(ws->con);
	if (ws->ses)
		WinHttpCloseHandle(ws->ses);
	dstr_free(&ws->frag);
	bfree(ws);
}

#else
/* ------------------------------------------------------- Mac y Linux */
#include <curl/curl.h>
#include <sys/select.h>
#include <errno.h>

struct tc_ws {
	CURL *c;
	curl_socket_t fd;
	volatile long aborted;
	uint8_t *in;      /* bytes recibidos sin procesar */
	size_t in_len, in_cap;
	struct dstr frag; /* mensaje fragmentado en curso */
	pthread_mutex_t send_mtx;
};

static bool wait_fd(curl_socket_t fd, bool for_recv, int ms)
{
	fd_set fs;
	FD_ZERO(&fs);
	FD_SET(fd, &fs);
	struct timeval tv = {ms / 1000, (ms % 1000) * 1000};
	int r = select((int)fd + 1, for_recv ? &fs : NULL, for_recv ? NULL : &fs, NULL, &tv);
	return r > 0;
}

static bool send_all(tc_ws_t *ws, const void *data, size_t len)
{
	const uint8_t *p = data;
	uint64_t deadline = os_gettime_ns() + 10000000000ULL;
	while (len) {
		size_t n = 0;
		CURLcode r = curl_easy_send(ws->c, p, len, &n);
		if (r == CURLE_AGAIN) {
			if (ws->aborted || os_gettime_ns() > deadline)
				return false;
			wait_fd(ws->fd, false, 200);
			continue;
		}
		if (r != CURLE_OK)
			return false;
		p += n;
		len -= n;
	}
	return true;
}

/* Lee lo que haya (o espera hasta ms). 1 = llego algo, 0 = nada, -1 = error */
static int fill(tc_ws_t *ws, int ms)
{
	if (ws->in_cap - ws->in_len < 16384) {
		ws->in_cap = ws->in_cap * 2 + 32768;
		if (ws->in_cap > WS_MAX_MSG + 65536)
			return -1;
		ws->in = brealloc(ws->in, ws->in_cap);
	}
	for (int waited = 0;;) {
		if (ws->aborted)
			return -1;
		size_t n = 0;
		/* curl puede tener datos TLS ya descifrados aunque select no
		 * marque el socket: siempre se intenta leer primero */
		CURLcode r = curl_easy_recv(ws->c, ws->in + ws->in_len, ws->in_cap - ws->in_len, &n);
		if (r == CURLE_OK) {
			if (n == 0)
				return -1; /* el servidor cerro */
			ws->in_len += n;
			return 1;
		}
		if (r != CURLE_AGAIN)
			return -1;
		if (waited >= ms)
			return 0;
		int step = ms - waited < 250 ? ms - waited : 250; /* para poder abortar */
		wait_fd(ws->fd, true, step);
		waited += step;
	}
}

static void consume(tc_ws_t *ws, size_t n)
{
	memmove(ws->in, ws->in + n, ws->in_len - n);
	ws->in_len -= n;
}

static bool send_frame(tc_ws_t *ws, int opcode, const void *data, size_t len)
{
	uint8_t hdr[14];
	size_t h = 0;
	hdr[h++] = 0x80 | (uint8_t)opcode;
	if (len < 126) {
		hdr[h++] = 0x80 | (uint8_t)len;
	} else if (len < 65536) {
		hdr[h++] = 0x80 | 126;
		hdr[h++] = (uint8_t)(len >> 8);
		hdr[h++] = (uint8_t)len;
	} else {
		hdr[h++] = 0x80 | 127;
		for (int i = 7; i >= 0; i--)
			hdr[h++] = (uint8_t)((uint64_t)len >> (8 * i));
	}
	uint8_t mask[4];
	for (int i = 0; i < 4; i++)
		mask[i] = (uint8_t)(rand() & 0xff);
	memcpy(hdr + h, mask, 4);
	h += 4;
	uint8_t *buf = bmalloc(h + len);
	memcpy(buf, hdr, h);
	for (size_t i = 0; i < len; i++)
		buf[h + i] = ((const uint8_t *)data)[i] ^ mask[i & 3];
	pthread_mutex_lock(&ws->send_mtx);
	bool ok = send_all(ws, buf, h + len);
	pthread_mutex_unlock(&ws->send_mtx);
	bfree(buf);
	return ok;
}

static void b64(const uint8_t *in, size_t n, char *out)
{
	static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t o = 0;
	for (size_t i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) |
			     (i + 2 < n ? in[i + 2] : 0);
		out[o++] = t[(v >> 18) & 63];
		out[o++] = t[(v >> 12) & 63];
		out[o++] = i + 1 < n ? t[(v >> 6) & 63] : '=';
		out[o++] = i + 2 < n ? t[v & 63] : '=';
	}
	out[o] = 0;
}

tc_ws_t *tc_ws_connect_ex(const char *url, const char *headers, char *err, size_t errlen)
{
	bool tls = strncmp(url, "wss://", 6) == 0;
	if (!tls && strncmp(url, "ws://", 5) != 0) {
		set_err(err, errlen, "URL no valida");
		return NULL;
	}
	const char *rest = url + (tls ? 6 : 5);
	const char *slash = strchr(rest, '/');
	struct dstr hostport = {0}, path = {0}, curl_url = {0};
	dstr_ncopy(&hostport, rest, slash ? (size_t)(slash - rest) : strlen(rest));
	dstr_copy(&path, slash ? slash : "/");
	dstr_printf(&curl_url, "%s://%s/", tls ? "https" : "http", hostport.array);

	tc_ws_t *ws = bzalloc(sizeof(*ws));
	pthread_mutex_init(&ws->send_mtx, NULL);
	ws->c = curl_easy_init();
	curl_easy_setopt(ws->c, CURLOPT_URL, curl_url.array);
	curl_easy_setopt(ws->c, CURLOPT_CONNECT_ONLY, 1L);
	curl_easy_setopt(ws->c, CURLOPT_CONNECTTIMEOUT, 10L);
	curl_easy_setopt(ws->c, CURLOPT_PROTOCOLS_STR, "http,https");
	curl_easy_setopt(ws->c, CURLOPT_NOSIGNAL, 1L);
	/* El WebSocket exige HTTP/1.1 (el ALPN de h2 romperia el Upgrade) */
	curl_easy_setopt(ws->c, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);
	curl_easy_setopt(ws->c, CURLOPT_SSL_ENABLE_ALPN, 0L);
	CURLcode r = curl_easy_perform(ws->c);
	if (r != CURLE_OK) {
		set_err(err, errlen, curl_easy_strerror(r));
		goto fail;
	}
	curl_socket_t fd;
	if (curl_easy_getinfo(ws->c, CURLINFO_ACTIVESOCKET, &fd) != CURLE_OK || fd == CURL_SOCKET_BAD) {
		set_err(err, errlen, "sin socket");
		goto fail;
	}
	ws->fd = fd;

	uint8_t key[16];
	for (int i = 0; i < 16; i++)
		key[i] = (uint8_t)(rand() & 0xff);
	char key64[32];
	b64(key, 16, key64);
	struct dstr req = {0};
	dstr_printf(&req,
		    "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
		    "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n%s%s\r\n",
		    path.array, hostport.array, key64,
		    headers && strstr(headers, "User-Agent:") ? "" : "User-Agent: " TC_USER_AGENT "\r\n",
		    headers ? headers : "");
	bool ok = send_all(ws, req.array, req.len);
	dstr_free(&req);
	if (!ok) {
		set_err(err, errlen, "no se pudo enviar el saludo");
		goto fail;
	}
	/* Respuesta HTTP: esperar a "\r\n\r\n" */
	uint64_t deadline = os_gettime_ns() + 10000000000ULL;
	size_t hdr_end = 0;
	while (!hdr_end) {
		if (os_gettime_ns() > deadline || fill(ws, 500) < 0) {
			set_err(err, errlen, "el servidor no respondio al saludo");
			goto fail;
		}
		for (size_t i = 3; i < ws->in_len; i++)
			if (memcmp(ws->in + i - 3, "\r\n\r\n", 4) == 0) {
				hdr_end = i + 1;
				break;
			}
	}
	if (ws->in_len < 12 || memcmp(ws->in + 9, "101", 3) != 0) {
		set_err(err, errlen, "el servidor rechazo el WebSocket");
		goto fail;
	}
	consume(ws, hdr_end);
	dstr_free(&hostport);
	dstr_free(&path);
	dstr_free(&curl_url);
	return ws;
fail:
	dstr_free(&hostport);
	dstr_free(&path);
	dstr_free(&curl_url);
	tc_ws_close(ws);
	return NULL;
}

int tc_ws_recv(tc_ws_t *ws, char **msg, size_t *len, int timeout_ms)
{
	uint64_t end = os_gettime_ns() + (uint64_t)timeout_ms * 1000000ULL;
	for (;;) {
		/* Intentar sacar un marco completo de lo ya recibido */
		if (ws->in_len >= 2) {
			uint8_t b0 = ws->in[0], b1 = ws->in[1];
			uint64_t flen = b1 & 0x7f;
			size_t h = 2;
			bool have = true;
			if (flen == 126) {
				if (ws->in_len < 4)
					have = false;
				else
					flen = (uint64_t)ws->in[2] << 8 | ws->in[3], h = 4;
			} else if (flen == 127) {
				if (ws->in_len < 10) {
					have = false;
				} else {
					flen = 0;
					for (int i = 0; i < 8; i++)
						flen = flen << 8 | ws->in[2 + i];
					h = 10;
				}
			}
			bool masked = b1 & 0x80; /* el servidor no deberia, pero se admite */
			if (have && masked)
				h += 4;
			if (flen > WS_MAX_MSG)
				return -1;
			if (have && ws->in_len >= h + flen) {
				uint8_t *p = ws->in + h;
				if (masked)
					for (uint64_t i = 0; i < flen; i++)
						p[i] ^= ws->in[h - 4 + (i & 3)];
				int op = b0 & 0x0f;
				bool fin = b0 & 0x80;
				if (op == 0x8) { /* cierre */
					send_frame(ws, 0x8, p, flen > 2 ? 2 : (size_t)flen);
					return -1;
				} else if (op == 0x9) { /* ping -> pong */
					send_frame(ws, 0xA, p, (size_t)flen);
					consume(ws, h + (size_t)flen);
					continue;
				} else if (op == 0xA) {
					consume(ws, h + (size_t)flen);
					continue;
				}
				dstr_ncat(&ws->frag, (const char *)p, (size_t)flen);
				consume(ws, h + (size_t)flen);
				if (fin) {
					if (len)
						*len = ws->frag.len;
					*msg = ws->frag.array ? ws->frag.array : bstrdup("");
					ws->frag.array = NULL;
					ws->frag.len = ws->frag.capacity = 0;
					return 1;
				}
				continue;
			}
		}
		uint64_t now = os_gettime_ns();
		if (now >= end)
			return 0;
		int r = fill(ws, (int)((end - now) / 1000000ULL) + 1);
		if (r < 0)
			return -1;
	}
}

bool tc_ws_send_text(tc_ws_t *ws, const char *text)
{
	return send_frame(ws, 0x1, text, strlen(text));
}

bool tc_ws_send_binary(tc_ws_t *ws, const void *data, size_t len)
{
	return send_frame(ws, 0x2, data, len);
}

void tc_ws_abort(tc_ws_t *ws)
{
	if (ws)
		os_atomic_set_long(&ws->aborted, 1);
}

void tc_ws_close(tc_ws_t *ws)
{
	if (!ws)
		return;
	if (ws->c && ws->fd && !ws->aborted)
		send_frame(ws, 0x8, "\x03\xe8", 2);
	if (ws->c)
		curl_easy_cleanup(ws->c);
	pthread_mutex_destroy(&ws->send_mtx);
	dstr_free(&ws->frag);
	bfree(ws->in);
	bfree(ws);
}
#endif
