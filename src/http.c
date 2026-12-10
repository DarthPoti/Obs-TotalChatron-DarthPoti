/* TotalChatron by DarthPoti - peticiones HTTPS sencillas (Twitch, Kick, YouTube, TikTok)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "http.h"
#include "version.h"
#include <util/bmem.h>
#include <util/base.h>
#include <util/dstr.h>
#include <string.h>
#include <stdbool.h>

#define MAX_RESPONSE (8 * 1024 * 1024) /* paginas de YouTube ~1,5 MB */

char *tc_url_encode(const char *s)
{
	static const char hex[] = "0123456789ABCDEF";
	struct dstr d = {0};
	dstr_reserve(&d, strlen(s) * 3 + 1);
	for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
		if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
		    (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.' || *p == '~') {
			char c[2] = {(char)*p, 0};
			dstr_cat(&d, c);
		} else {
			char c[4] = {'%', hex[*p >> 4], hex[*p & 15], 0};
			dstr_cat(&d, c);
		}
	}
	if (!d.array)
		dstr_copy(&d, "");
	return d.array;
}

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>

static wchar_t *wide(const char *s)
{
	int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
	wchar_t *w = bzalloc(sizeof(wchar_t) * (n > 0 ? n : 1));
	if (n > 0)
		MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
	return w;
}

char *tc_http_ex(const char *method, const char *url, const char *headers, const char *body, long *status,
		 size_t *out_len, const char *want_header, char **header_value)
{
	URL_COMPONENTS uc;
	wchar_t host[256], path[4096], extra[4096];
	wchar_t *wurl = wide(url), *wmethod = wide(method), *whead = NULL;
	HINTERNET ses = NULL, con = NULL, req = NULL;
	char *buf = NULL;
	size_t len = 0, cap = 0;
	DWORD code = 0, sz = sizeof(code);
	bool ok = false;
	*status = 0;
	if (header_value)
		*header_value = NULL;

	memset(&uc, 0, sizeof(uc));
	uc.dwStructSize = sizeof(uc);
	uc.lpszHostName = host;
	uc.dwHostNameLength = 256;
	uc.lpszUrlPath = path;
	uc.dwUrlPathLength = 4096;
	uc.lpszExtraInfo = extra;
	uc.dwExtraInfoLength = 4096;
	if (!WinHttpCrackUrl(wurl, 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
		blog(LOG_WARNING, "[TotalChatron] URL no valida: %s", url);
		goto fin;
	}
	/* la ruta que se pide lleva tambien el ?parametros */
	wcsncat(path, extra, 4095 - wcslen(path));
	ses = WinHttpOpen(TC_USER_AGENT_W, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
			  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!ses)
		goto fin;
	WinHttpSetTimeouts(ses, 10000, 10000, 15000, 20000);
	con = WinHttpConnect(ses, host, uc.nPort, 0);
	if (!con)
		goto fin;
	req = WinHttpOpenRequest(con, wmethod, path, NULL, WINHTTP_NO_REFERER,
				 WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
	if (!req)
		goto fin;
	if (headers && *headers) {
		whead = wide(headers);
		WinHttpAddRequestHeaders(req, whead, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
	}
	DWORD blen = body ? (DWORD)strlen(body) : 0;
	if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
				blen ? (LPVOID)body : WINHTTP_NO_REQUEST_DATA, blen, blen, 0) ||
	    !WinHttpReceiveResponse(req, NULL))
		goto fin;
	WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			    WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
	if (want_header && header_value) {
		wchar_t *wname = wide(want_header);
		wchar_t hv[4096];
		DWORD hsz = sizeof(hv);
		if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CUSTOM, wname, hv, &hsz, WINHTTP_NO_HEADER_INDEX)) {
			int n = WideCharToMultiByte(CP_UTF8, 0, hv, -1, NULL, 0, NULL, NULL);
			*header_value = bzalloc(n > 0 ? n : 1);
			if (n > 0)
				WideCharToMultiByte(CP_UTF8, 0, hv, -1, *header_value, n, NULL, NULL);
		}
		bfree(wname);
	}
	for (;;) {
		DWORD avail = 0, got = 0;
		if (!WinHttpQueryDataAvailable(req, &avail))
			goto fin;
		if (!avail)
			break;
		if (len + avail + 1 > cap) {
			cap = (len + avail + 1) * 2;
			if (cap > MAX_RESPONSE)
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
	if (out_len)
		*out_len = len;
	ok = true;
	*status = (long)code;
fin:;
	DWORD err = ok ? 0 : GetLastError();
	if (req)
		WinHttpCloseHandle(req);
	if (con)
		WinHttpCloseHandle(con);
	if (ses)
		WinHttpCloseHandle(ses);
	bfree(wurl);
	bfree(wmethod);
	bfree(whead);
	if (!ok) {
		blog(LOG_WARNING, "[TotalChatron] fallo la conexion con %s (error %lu)", url,
		     (unsigned long)err);
		bfree(buf);
		return NULL;
	}
	return buf;
}

#else
#include <curl/curl.h>
#include <strings.h>

struct membuf {
	char *data;
	size_t len;
};

static size_t on_data(void *ptr, size_t size, size_t n, void *user)
{
	struct membuf *m = user;
	size_t add = size * n;
	if (m->len + add > MAX_RESPONSE)
		return 0;
	m->data = brealloc(m->data, m->len + add + 1);
	memcpy(m->data + m->len, ptr, add);
	m->len += add;
	m->data[m->len] = 0;
	return add;
}

struct hdrwant {
	const char *name;
	char *value;
};

static size_t on_header(char *buf, size_t size, size_t n, void *user)
{
	struct hdrwant *h = user;
	size_t len = size * n, nl = strlen(h->name);
	if (!h->value && len > nl + 1 && strncasecmp(buf, h->name, nl) == 0 && buf[nl] == ':') {
		const char *v = buf + nl + 1;
		while (*v == ' ')
			v++;
		size_t vl = len - (size_t)(v - buf);
		while (vl && (v[vl - 1] == '\r' || v[vl - 1] == '\n'))
			vl--;
		h->value = bmalloc(vl + 1);
		memcpy(h->value, v, vl);
		h->value[vl] = 0;
	}
	return len;
}

char *tc_http_ex(const char *method, const char *url, const char *headers, const char *body, long *status,
		 size_t *out_len, const char *want_header, char **header_value)
{
	struct membuf m = {0};
	struct hdrwant hw = {want_header, NULL};
	struct curl_slist *hl = NULL;
	*status = 0;
	CURL *c = curl_easy_init();
	if (!c)
		return NULL;
	if (headers) {
		char *copy = bstrdup(headers);
		for (char *line = strtok(copy, "\r\n"); line; line = strtok(NULL, "\r\n"))
			hl = curl_slist_append(hl, line);
		bfree(copy);
	}
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_USERAGENT, TC_USER_AGENT);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 20L);
	/* Solo HTTPS; http:// unicamente hacia este mismo PC (pruebas) */
	curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR,
			 strncmp(url, "http://127.0.0.1", 16) == 0 ? "http" : "https");
	curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method);
	if (body)
		curl_easy_setopt(c, CURLOPT_POSTFIELDS, body);
	else if (strcmp(method, "POST") == 0)
		curl_easy_setopt(c, CURLOPT_POSTFIELDS, "");
	if (hl)
		curl_easy_setopt(c, CURLOPT_HTTPHEADER, hl);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &m);
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	if (want_header && header_value) {
		curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, on_header);
		curl_easy_setopt(c, CURLOPT_HEADERDATA, &hw);
	}
	CURLcode r = curl_easy_perform(c);
	long code = 0;
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
	curl_easy_cleanup(c);
	curl_slist_free_all(hl);
	if (r != CURLE_OK) {
		blog(LOG_WARNING, "[TotalChatron] fallo la conexion con %s: %s", url, curl_easy_strerror(r));
		bfree(m.data);
		bfree(hw.value);
		return NULL;
	}
	*status = code;
	if (header_value)
		*header_value = hw.value;
	else
		bfree(hw.value);
	if (out_len)
		*out_len = m.len;
	if (!m.data)
		m.data = bzalloc(1);
	return m.data;
}
#endif

char *tc_http(const char *method, const char *url, const char *headers, const char *body, long *status)
{
	return tc_http_ex(method, url, headers, body, status, NULL, NULL, NULL);
}
