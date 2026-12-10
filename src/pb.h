/* TotalChatron by DarthPoti - lector/escritor minimo de protobuf (TikTok)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <util/dstr.h>

typedef struct {
	const uint8_t *p, *end;
} pb_reader_t;

typedef struct {
	uint32_t field;
	int type;          /* 0 varint, 1 fixed64, 2 bytes, 5 fixed32 */
	uint64_t num;      /* varint */
	const uint8_t *data; /* bytes */
	size_t len;
} pb_field_t;

static inline pb_reader_t pb_reader(const void *data, size_t len)
{
	pb_reader_t r = {(const uint8_t *)data, (const uint8_t *)data + len};
	return r;
}

static inline bool pb_varint(pb_reader_t *r, uint64_t *v)
{
	uint64_t out = 0;
	for (int s = 0; s < 64 && r->p < r->end; s += 7) {
		uint8_t b = *r->p++;
		out |= (uint64_t)(b & 0x7f) << s;
		if (!(b & 0x80)) {
			*v = out;
			return true;
		}
	}
	return false;
}

/* Siguiente campo. false al final o si los datos estan mal. */
static inline bool pb_next(pb_reader_t *r, pb_field_t *f)
{
	uint64_t key;
	if (r->p >= r->end || !pb_varint(r, &key))
		return false;
	f->field = (uint32_t)(key >> 3);
	f->type = (int)(key & 7);
	f->data = NULL;
	f->len = 0;
	f->num = 0;
	switch (f->type) {
	case 0:
		return pb_varint(r, &f->num);
	case 1:
		if (r->end - r->p < 8)
			return false;
		r->p += 8;
		return true;
	case 5:
		if (r->end - r->p < 4)
			return false;
		r->p += 4;
		return true;
	case 2: {
		uint64_t l;
		if (!pb_varint(r, &l) || l > (uint64_t)(r->end - r->p))
			return false;
		f->data = r->p;
		f->len = (size_t)l;
		r->p += l;
		return true;
	}
	default:
		return false;
	}
}

static inline bool pb_streq(const pb_field_t *f, const char *s)
{
	size_t n = strlen(s);
	return f->type == 2 && f->len == n && memcmp(f->data, s, n) == 0;
}

/* Escritura */
static inline void pbw_varint(struct dstr *o, uint64_t v)
{
	do {
		char b = (char)(v & 0x7f);
		v >>= 7;
		if (v)
			b |= (char)0x80;
		dstr_ncat(o, &b, 1);
	} while (v);
}

static inline void pbw_uint(struct dstr *o, uint32_t field, uint64_t v)
{
	pbw_varint(o, (uint64_t)field << 3);
	pbw_varint(o, v);
}

static inline void pbw_bytes(struct dstr *o, uint32_t field, const void *data, size_t len)
{
	pbw_varint(o, (uint64_t)field << 3 | 2);
	pbw_varint(o, len);
	if (len)
		dstr_ncat(o, (const char *)data, len);
}

static inline void pbw_str(struct dstr *o, uint32_t field, const char *s)
{
	pbw_bytes(o, field, s, strlen(s));
}
