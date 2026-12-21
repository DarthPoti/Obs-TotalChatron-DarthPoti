/* TotalChatron by DarthPoti - dibujo de tarjetas de chat con Qt
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Cada mensaje se dibuja UNA vez como tarjeta (QPainter sobre QImage) en
 * el hilo de dibujo de la fuente. No usa libobs: en Windows va en
 * totalchatron-ui.dll. Estilos y fondos de Patricia (multichat/diseno/v1.1):
 * un estilo (letra, nombre, chip, efectos) se combina con un fondo (la caja
 * de cada mensaje). Las animaciones de entrada las hace la fuente. */
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QTextDocument>
#include <QTextBlock>
#include <QTextLayout>
#include <QTextCursor>
#include <QAbstractTextDocumentLayout>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QDir>
#include <QUrl>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "chat.h"
#include "raster-api.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace {

const QColor net_color[TC_PLATFORM_COUNT] = {QColor(0x8b, 0x6f, 0xd6), QColor(0x53, 0xb2, 0x5d), QColor(0xd6, 0x52, 0x52),
					     QColor(0x4f, 0xc1, 0xbb), QColor(0xe0, 0x7b, 0xc8)};
const char *net_chip[TC_PLATFORM_COUNT] = {"TW", "KK", "YT", "TT", "SV"};

QColor mix(const QColor &a, const QColor &b, double k) /* k = cuanto de b */
{
	return QColor(int(a.red() + (b.red() - a.red()) * k), int(a.green() + (b.green() - a.green()) * k),
		      int(a.blue() + (b.blue() - a.blue()) * k), int(a.alpha() + (b.alpha() - a.alpha()) * k));
}

QColor lighten(const QColor &c, double k)
{
	return mix(c, QColor(255, 255, 255), k);
}

QColor rgba(int r, int g, int b, double a)
{
	return QColor(r, g, b, int(a * 255));
}

/* Colores de nombre de Twitch muy oscuros (azul puro...) no se leen sobre
 * fondo oscuro: aclarar hasta que se lean */
QColor readable(QColor c)
{
	for (int i = 0; i < 6; i++) {
		double lum = 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF();
		if (lum >= 0.42)
			break;
		c = lighten(c, 0.22);
	}
	return c;
}

QColor argb(uint32_t v)
{
	return QColor((v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff, (v >> 24) & 0xff);
}

QString esc(const std::string &s)
{
	return QString::fromUtf8(s.c_str()).toHtmlEscaped();
}

bool is(const char *a, const char *b)
{
	return a && !strcmp(a, b);
}

/* Desenfoque de caja (3 pasadas ~ gaussiano) sobre una imagen ARGB32
 * premultiplicada. Para halos y sombras de tarjetas pequenas. */
void blur(QImage &img, int radius)
{
	if (radius < 1)
		return;
	const int w = img.width(), h = img.height();
	const int n = radius * 2 + 1;
	std::vector<uint32_t> tmp((size_t)w * h);
	for (int pass = 0; pass < 3; pass++) {
		for (int y = 0; y < h; y++) {
			const uint32_t *src = (const uint32_t *)img.constScanLine(y);
			uint32_t *dst = &tmp[(size_t)y * w];
			int acc[4] = {0, 0, 0, 0};
			for (int x = -radius; x <= radius; x++) {
				uint32_t p = src[std::clamp(x, 0, w - 1)];
				for (int c = 0; c < 4; c++)
					acc[c] += (p >> (c * 8)) & 0xff;
			}
			for (int x = 0; x < w; x++) {
				uint32_t o = 0;
				for (int c = 0; c < 4; c++)
					o |= (uint32_t)(acc[c] / n) << (c * 8);
				dst[x] = o;
				uint32_t pa = src[std::clamp(x + radius + 1, 0, w - 1)];
				uint32_t pr = src[std::clamp(x - radius, 0, w - 1)];
				for (int c = 0; c < 4; c++)
					acc[c] += (int)((pa >> (c * 8)) & 0xff) - (int)((pr >> (c * 8)) & 0xff);
			}
		}
		for (int x = 0; x < w; x++) {
			int acc[4] = {0, 0, 0, 0};
			for (int y = -radius; y <= radius; y++) {
				uint32_t p = tmp[(size_t)std::clamp(y, 0, h - 1) * w + x];
				for (int c = 0; c < 4; c++)
					acc[c] += (p >> (c * 8)) & 0xff;
			}
			for (int y = 0; y < h; y++) {
				uint32_t o = 0;
				for (int c = 0; c < 4; c++)
					o |= (uint32_t)(acc[c] / n) << (c * 8);
				((uint32_t *)img.scanLine(y))[x] = o;
				uint32_t pa = tmp[(size_t)std::clamp(y + radius + 1, 0, h - 1) * w + x];
				uint32_t pr = tmp[(size_t)std::clamp(y - radius, 0, h - 1) * w + x];
				for (int c = 0; c < 4; c++)
					acc[c] += (int)((pa >> (c * 8)) & 0xff) - (int)((pr >> (c * 8)) & 0xff);
			}
		}
	}
}

/* Copia de la capa con otro color (para halos y sombras) */
QImage tinted(const QImage &layer, const QColor &c)
{
	QImage t = layer.copy();
	QPainter p(&t);
	p.setCompositionMode(QPainter::CompositionMode_SourceIn);
	p.fillRect(t.rect(), c);
	return t;
}

/* ------------------------------------------------------------ como es cada estilo */

enum NameMode { NM_NET, NM_GLOW, NM_BONE, NM_NET75, NM_HOLO, NM_VISOR, NM_PLAIN };
enum ChipMode { CH_FILLED, CH_NEON, CH_BRACKETS, CH_AMBER, CH_SKEW, CH_HOLO };
enum TextFx { FX_NONE, FX_NEON, FX_HOLO };
enum Mark { MK_NONE, MK_TICK, MK_CHEVRON };

struct Look {
	double tam = 17;        /* tamano de serie del estilo (a 1080p) */
	QString body = "Inter"; /* letra del texto */
	QString name_font;      /* vacia = la del texto, SemiBold */
	bool name_upper = false;
	double name_spacing = 0; /* em */
	NameMode name = NM_NET;
	ChipMode chip = CH_FILLED;
	bool header_block = false; /* nombre en su linea, encima del texto */
	double header_scale = 1;
	bool avatar = false;   /* circulo con la inicial (Capsulas) */
	bool one_line = false; /* una linea con puntos suspensivos */
	bool show_time = false;
	QColor text = QColor(0xe6, 0xeb, 0xf0);
	bool text_upper = false;
	double text_scale = 1;
	bool text_bold = false;
	TextFx fx = FX_NONE;
	QString name_suffix;
	Mark mark = MK_NONE;
	bool visor = false;    /* negro opaco, barra gruesa, ignora el fondo */
	QColor label_override; /* color de rotulos (Escuadra: ambar) */
	QString label_prefix;  /* "# " Terminal, "▸ " Escuadra */
	QString label_font = "Oswald";
	bool label_inline = false; /* Rafaga/Teletipo: rotulo en la misma linea */
	double line = 1.35;
};

Look look_for(const char *style)
{
	Look k;
	if (is(style, "neon")) {
		k.tam = 18;
		k.name_font = "Oswald";
		k.name_upper = true;
		k.name_spacing = 0.04;
		k.name = NM_GLOW;
		k.chip = CH_NEON;
		k.fx = FX_NEON;
	} else if (is(style, "capsulas")) {
		k.header_block = true;
		k.header_scale = 0.75;
		k.avatar = true;
	} else if (is(style, "rafaga")) {
		k.tam = 14;
		k.one_line = true;
		k.name_suffix = ":";
		k.label_inline = true;
	} else if (is(style, "visor")) {
		k.tam = 21;
		k.visor = true;
		k.name = NM_VISOR;
		k.text = QColor(255, 255, 255);
		k.text_bold = true;
	} else if (is(style, "columna")) {
		k.tam = 30;
		k.header_block = true;
		k.header_scale = 0.72;
	} else if (is(style, "teletipo")) {
		k.tam = 18;
		k.one_line = true;
		k.label_inline = true;
	} else if (is(style, "terminal")) {
		k.tam = 16;
		k.body = "Share Tech Mono";
		k.name_font = "Share Tech Mono";
		k.name = NM_PLAIN;
		k.chip = CH_BRACKETS;
		k.show_time = true;
		k.name_suffix = ">";
		k.label_prefix = "# ";
		k.label_font = "Share Tech Mono";
	} else if (is(style, "holo")) {
		k.name = NM_HOLO;
		k.chip = CH_HOLO;
		k.text = QColor(0xd7, 0xe9, 0xff);
		k.fx = FX_HOLO;
	} else if (is(style, "vanguardia")) {
		k.name_font = "Oswald";
		k.name_upper = true;
		k.name_spacing = 0.06;
		k.name = NM_BONE;
		k.chip = CH_SKEW;
		k.mark = MK_TICK;
		k.text = QColor(0xe6, 0xe2, 0xd9);
	} else if (is(style, "escuadra")) {
		k.name_font = "Oswald";
		k.name_upper = true;
		k.name_spacing = 0.05;
		k.name = NM_NET75;
		k.chip = CH_AMBER;
		k.mark = MK_CHEVRON;
		k.text = QColor(0xe6, 0xe2, 0xd3);
		k.text_upper = true;
		k.text_scale = 0.9;
		k.label_override = QColor(0xd9, 0xa4, 0x41);
		k.label_prefix = QString::fromUtf8("▸ ");
		k.label_font = "Share Tech Mono";
	}
	return k;
}

/* Margenes interiores de cada fondo (a 17 px; se escalan) */
struct Pad {
	double l = 11, t = 7, r = 11, b = 7;
};

Pad pad_for(const char *bg, const Look &k)
{
	Pad p;
	if (k.visor)
		return Pad{12 + 6, 8, 12, 8};
	if (is(bg, "capsula"))
		p.l = p.r = 16;
	else if (is(bg, "sin"))
		p = Pad{4, 2, 4, 2};
	else if (is(bg, "malecon"))
		p.r = 46;
	else if (is(bg, "metropolis"))
		p.b = 12;
	else if (is(bg, "circuito"))
		p = Pad{14, 8, 14, 8};
	else if (is(bg, "arcade"))
		p = Pad{10 + 4, 8 + 4, 10 + 4, 8 + 4};
	else if (is(bg, "corchetes"))
		p = Pad{13, 8, 13, 8};
	else if (is(bg, "carbono"))
		p.b = 9;
	else if (is(bg, "esquirla"))
		p = Pad{14, 8, 18, 8};
	else if (is(bg, "parte"))
		p = Pad{16, 7, 14, 7};
	else if (is(bg, "filo"))
		p.l = 11 + 3;
	if (k.one_line) {
		p.t = p.b = 2;
		p.l = std::max(p.l, 8.0);
		p.r = std::max(p.r, 8.0);
	}
	return p;
}

/* Edificios de Metropolis: siempre los mismos */
void paint_skyline(QPainter &p, const QRectF &r, double s)
{
	unsigned seed = 7;
	auto rnd = [&seed]() {
		seed = seed * 1103515245u + 12345u;
		return (seed >> 16) & 0x7fff;
	};
	double x = r.left();
	const double base = r.bottom();
	const double maxh = r.height() * 0.6;
	while (x < r.right()) {
		double bw = (14 + rnd() % 22) * s, bh = maxh * (0.35 + (rnd() % 60) / 100.0);
		p.fillRect(QRectF(x, base - bh, bw - 2 * s, bh), QColor(0x18, 0x20, 0x3a));
		for (double wy = base - bh + 4 * s; wy < base - 4 * s; wy += 6 * s)
			for (double wx = x + 3 * s; wx < x + bw - 5 * s; wx += 5 * s)
				if (rnd() % 5 == 0)
					p.fillRect(QRectF(wx, wy, 2 * s, 2 * s),
						   rnd() % 2 ? QColor(0xff, 0xd2, 0x7a) : QColor(0x8c, 0xbf, 0xff));
		x += bw;
	}
}

QPainterPath cut_poly(const QRectF &r, double c, bool top_left)
{
	QPolygonF poly;
	if (top_left)
		poly << QPointF(r.left() + c, r.top()) << QPointF(r.right(), r.top()) << QPointF(r.right(), r.bottom() - c)
		     << QPointF(r.right() - c, r.bottom()) << QPointF(r.left(), r.bottom()) << QPointF(r.left(), r.top() + c);
	else
		poly << r.topLeft() << r.topRight() << QPointF(r.right(), r.bottom() - c) << QPointF(r.right() - c, r.bottom())
		     << r.bottomLeft();
	QPainterPath path;
	path.addPolygon(poly);
	path.closeSubpath();
	return path;
}

/* Caja de cada mensaje. r = caja completa (sin el avatar) */
void paint_bg(QPainter &p, const char *bg, const QRectF &r, const QColor &net, const Look &k, double s, uint32_t base_bg)
{
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	auto rounded = [&](double rad) {
		QPainterPath path;
		path.addRoundedRect(r, rad, rad);
		return path;
	};
	if (k.visor) {
		p.fillRect(r, Qt::black);
		p.fillRect(QRectF(r.left(), r.top(), 6 * s, r.height()), net);
	} else if (is(bg, "vidrio")) {
		QPainterPath path = rounded(10 * s);
		p.fillPath(path, rgba(0x2a, 0x33, 0x40, 0.55)); /* sin desenfoque real del fondo: velo */
		p.fillPath(path, rgba(230, 235, 240, 0.10));
		p.setPen(QPen(rgba(255, 255, 255, 0.14), 1));
		p.drawPath(path);
	} else if (is(bg, "capsula")) {
		QPainterPath path;
		if (k.avatar) { /* burbuja 16/16/16/4 */
			double R = 16 * s, R2 = 4 * s;
			path.moveTo(r.left() + R2, r.bottom());
			path.arcTo(QRectF(r.left(), r.bottom() - 2 * R2, 2 * R2, 2 * R2), 270, -90);
			path.lineTo(r.left(), r.top() + R);
			path.arcTo(QRectF(r.left(), r.top(), 2 * R, 2 * R), 180, -90);
			path.lineTo(r.right() - R, r.top());
			path.arcTo(QRectF(r.right() - 2 * R, r.top(), 2 * R, 2 * R), 90, -90);
			path.lineTo(r.right(), r.bottom() - R);
			path.arcTo(QRectF(r.right() - 2 * R, r.bottom() - 2 * R, 2 * R, 2 * R), 0, -90);
			path.closeSubpath();
		} else {
			path.addRoundedRect(r, r.height() / 2, r.height() / 2);
		}
		p.fillPath(path, rgba(0x1a, 0x21, 0x2b, 0.92));
	} else if (is(bg, "ventana")) {
		QPainterPath path = rounded(6 * s);
		p.fillPath(path, QColor(0x1a, 0x21, 0x2b));
		p.setPen(QPen(QColor(0x26, 0x30, 0x41), 1));
		p.drawPath(path);
	} else if (is(bg, "sin")) {
		/* sin caja: el texto lleva sombra */
	} else if (is(bg, "filo")) {
		QLinearGradient g(r.topLeft(), r.topRight());
		g.setColorAt(0, rgba(17, 22, 29, 0.78));
		g.setColorAt(0.92, rgba(17, 22, 29, 0));
		p.fillRect(r, g);
		p.fillRect(QRectF(r.left(), r.top(), 3 * s, r.height()), net);
	} else if (is(bg, "horizonte")) {
		QPainterPath path = rounded(4 * s);
		QLinearGradient g(r.topLeft(), r.bottomLeft());
		g.setColorAt(0, QColor(0x2a, 0x14, 0x40));
		g.setColorAt(0.58, QColor(0x5a, 0x1f, 0x4f));
		g.setColorAt(1, QColor(0xc2, 0x45, 0x5a));
		p.fillPath(path, g);
		p.setClipPath(path);
		double gy = r.top() + r.height() * 0.62;
		for (double x = r.left(); x < r.right(); x += 22 * s)
			p.fillRect(QRectF(x, gy, 1, r.bottom() - gy), rgba(255, 140, 170, 0.28));
		for (double y = gy; y < r.bottom(); y += 7 * s)
			p.fillRect(QRectF(r.left(), y, r.width(), 1), rgba(255, 140, 170, 0.3));
		p.fillRect(QRectF(r.left(), r.top(), r.width(), 2 * s), QColor(0xff, 0x8f, 0xb0));
	} else if (is(bg, "malecon")) {
		QPainterPath path = rounded(4 * s);
		QLinearGradient g(r.topLeft(), QPointF(r.right(), r.top() + r.height() * 0.2));
		g.setColorAt(0, QColor(0xe0, 0x7a, 0x52));
		g.setColorAt(0.52, QColor(0xc9, 0x50, 0x6e));
		g.setColorAt(1, QColor(0x4f, 0x3a, 0x80));
		p.fillPath(path, g);
		p.setClipPath(path);
		double d = 30 * s; /* sol a rayas abajo a la derecha */
		QRectF sun(r.right() - 8 * s - d, r.bottom() - d + 10 * s, d, d);
		QPainterPath sp;
		sp.addEllipse(sun);
		p.setClipPath(sp, Qt::IntersectClip);
		for (double y = sun.top(); y < sun.bottom(); y += 7 * s)
			p.fillRect(QRectF(sun.left(), y, d, 5 * s), QColor(0xff, 0xd2, 0x7a));
	} else if (is(bg, "metropolis")) {
		QPainterPath path;
		path.addRoundedRect(r.adjusted(0, 0, 0, 4 * s), 4 * s, 4 * s);
		p.setClipRect(r);
		QLinearGradient g(r.topLeft(), r.bottomLeft());
		g.setColorAt(0, QColor(0x0b, 0x0f, 0x1c));
		g.setColorAt(1, QColor(0x14, 0x1a, 0x33));
		p.fillPath(path, g);
		paint_skyline(p, r.adjusted(0, 0, 0, -2 * s), s);
		p.fillRect(QRectF(r.left(), r.bottom() - 2 * s, r.width(), 2 * s), net);
	} else if (is(bg, "circuito")) {
		p.fillPath(cut_poly(r, 10 * s, true), net);
		QLinearGradient g(r.topLeft(), r.bottomRight());
		g.setColorAt(0, QColor(0x1a, 0x21, 0x2b));
		g.setColorAt(1, QColor(0x12, 0x18, 0x20));
		double in = 1.5 * s;
		p.fillPath(cut_poly(r.adjusted(in, in, -in, -in), 10 * s - in * 0.6, true), g);
		double py = r.bottom() - 6.5 * s, px2 = r.right() - 16 * s, px1 = px2 - 42 * s;
		p.fillRect(QRectF(px1 + 4 * s, py - 0.5, px2 - px1 - 8 * s, 1), rgba(207, 70, 85, 0.6));
		p.setBrush(QColor(0xcf, 0x46, 0x55));
		p.drawEllipse(QPointF(px1 + 4 * s, py), 2 * s, 2 * s);
		p.drawEllipse(QPointF(px2 - 4 * s, py), 2 * s, 2 * s);
	} else if (is(bg, "arcade")) {
		double b = 4 * s;
		QRectF in = r.adjusted(b, b, -b, -b);
		p.fillRect(in.adjusted(-b, 0, b, 0), net);
		p.fillRect(in.adjusted(0, -b, 0, b), net);
		p.fillRect(in, QColor(0x11, 0x16, 0x1d));
	} else if (is(bg, "interferencia")) {
		p.fillRect(r, rgba(17, 22, 29, 0.85));
	} else if (is(bg, "corchetes")) {
		p.fillRect(r, rgba(17, 22, 29, 0.6));
		double L = 12 * s, T = 2 * s;
		p.fillRect(QRectF(r.left(), r.top(), L, T), net);
		p.fillRect(QRectF(r.left(), r.top(), T, L), net);
		p.fillRect(QRectF(r.right() - L, r.top(), L, T), net);
		p.fillRect(QRectF(r.right() - T, r.top(), T, L), net);
		p.fillRect(QRectF(r.left(), r.bottom() - T, L, T), net);
		p.fillRect(QRectF(r.left(), r.bottom() - L, T, L), net);
		p.fillRect(QRectF(r.right() - L, r.bottom() - T, L, T), net);
		p.fillRect(QRectF(r.right() - T, r.bottom() - L, T, L), net);
	} else if (is(bg, "rejilla")) {
		p.fillRect(r, QColor(0x0d, 0x13, 0x1c));
		QColor g(62, 143, 214, 51);
		for (double x = r.left(); x < r.right(); x += 18 * s)
			p.fillRect(QRectF(x, r.top(), 1, r.height()), g);
		for (double y = r.bottom(); y > r.top(); y -= 12 * s)
			p.fillRect(QRectF(r.left(), y, r.width(), 1), g);
		QLinearGradient lg(r.topLeft(), r.bottomLeft());
		lg.setColorAt(0.4, rgba(62, 143, 214, 0));
		lg.setColorAt(1, rgba(62, 143, 214, 0.28));
		p.fillRect(r, lg);
		p.fillRect(QRectF(r.left(), r.top(), r.width(), 1), QColor(0x3e, 0x8f, 0xd6));
	} else if (is(bg, "holo")) {
		QPainterPath path = rounded(3 * s);
		QLinearGradient g(r.topLeft(), r.topRight());
		g.setColorAt(0, rgba(62, 143, 214, 0.2));
		g.setColorAt(1, rgba(62, 143, 214, 0.05));
		p.fillPath(path, g);
		for (int i = 0; i < 6; i++) { /* brillo interior */
			p.setPen(QPen(rgba(62, 143, 214, 0.35 * (1 - i / 6.0) * 0.5), 2 * s));
			p.drawRect(r.adjusted(i * 2 * s, i * 2 * s, -i * 2 * s, -i * 2 * s));
		}
		p.setPen(Qt::NoPen);
		for (double y = r.top(); y < r.bottom(); y += 3 * s)
			p.fillRect(QRectF(r.left(), y, r.width(), 1), rgba(140, 191, 255, 0.12));
		p.setPen(QPen(rgba(140, 191, 255, 0.5), 1));
		p.drawPath(path);
	} else if (is(bg, "carbono")) {
		QPainterPath path = rounded(4 * s);
		p.setClipPath(path);
		p.fillRect(r, QColor(0x12, 0x16, 0x1c));
		p.setPen(QPen(QColor(0x1b, 0x20, 0x28), 4 * s * 0.7071));
		for (double x = r.left() - r.height(); x < r.right(); x += 8 * s)
			p.drawLine(QPointF(x, r.bottom()), QPointF(x + r.height(), r.top()));
		p.setPen(Qt::NoPen);
		QLinearGradient g(r.topLeft(), r.topRight());
		g.setColorAt(0, QColor(0xcf, 0x46, 0x55));
		g.setColorAt(1, QColor(0x3e, 0x8f, 0xd6));
		p.fillRect(QRectF(r.left(), r.bottom() - 2 * s, r.width(), 2 * s), g);
	} else if (is(bg, "esquirla")) {
		double c = 14 * s;
		QPainterPath path = cut_poly(r, c, false);
		p.fillPath(path, rgba(18, 26, 34, 0.92));
		p.setClipPath(path);
		p.fillRect(QRectF(r.left(), r.top(), 4 * s, r.height()), net);
		p.fillRect(QRectF(r.left(), r.bottom() - 1, r.width() - c, 1), rgba(236, 230, 218, 0.3));
		QPolygonF tri;
		tri << QPointF(r.right() - 9 * s, r.top()) << r.topRight() << QPointF(r.right(), r.top() + 9 * s);
		p.setBrush(QColor(0xcf, 0x46, 0x55));
		p.drawPolygon(tri);
	} else if (is(bg, "parte")) {
		QLinearGradient g(r.topLeft(), r.topRight());
		g.setColorAt(0, rgba(26, 31, 22, 0.92));
		g.setColorAt(1, rgba(15, 18, 13, 0.85));
		p.fillRect(r, g);
		p.save(); /* franja de aviso */
		p.setClipRect(QRectF(r.left(), r.top(), 6 * s, r.height()));
		p.fillRect(r, QColor(0x14, 0x17, 0x0f));
		p.setPen(QPen(QColor(0xd9, 0xa4, 0x41), 3 * s * 0.7071));
		for (double y = r.top() - 10 * s; y < r.bottom() + 10 * s; y += 6 * s * 1.4142)
			p.drawLine(QPointF(r.left() - 2 * s, y + 8 * s), QPointF(r.left() + 8 * s, y - 2 * s));
		p.restore();
		QColor amber(217, 164, 65, 179);
		p.fillRect(QRectF(r.right() - 10 * s, r.top() + 4 * s, 6 * s, 1), amber);
		p.fillRect(QRectF(r.right() - 10 * s, r.bottom() - 5 * s, 6 * s, 1), amber);
		p.fillRect(QRectF(r.left(), r.top(), r.width(), 1), QColor(217, 164, 65, 115));
	} else { /* placa (de serie) */
		p.fillPath(rounded(6 * s), argb(base_bg ? base_bg : 0xE011161D));
	}
	p.restore();
}

/* Marcas que van como imagen dentro del texto */
QImage mark_image(Mark m, uint32_t flags, const QColor &net, int px)
{
	if (m == MK_TICK) {
		QImage img(std::max(4, int(px * 0.5)), std::max(4, int(px * 0.9)), QImage::Format_ARGB32_Premultiplied);
		img.fill(Qt::transparent);
		QPainter p(&img);
		p.setRenderHint(QPainter::Antialiasing);
		double w = 3.0 * px / 17, h = 0.8 * px, sk = h * 0.32;
		double x0 = (img.width() - w - sk) / 2, y0 = (img.height() - h) / 2;
		QPolygonF poly; /* 3 px inclinado 18 grados */
		poly << QPointF(x0 + sk, y0) << QPointF(x0 + sk + w, y0) << QPointF(x0 + w, y0 + h) << QPointF(x0, y0 + h);
		p.setPen(Qt::NoPen);
		p.setBrush(net);
		p.drawPolygon(poly);
		return img;
	}
	if (m == MK_CHEVRON) {
		int level = flags & (TC_F_MOD | TC_F_OWNER) ? 3 : flags & TC_F_VIP ? 2 : flags & TC_F_SUB ? 1 : 0;
		if (!level)
			return QImage();
		const double S = px * 1.05 / 20.0;
		QImage img(int(20 * S) + 2, int(16 * S) + 2, QImage::Format_ARGB32_Premultiplied);
		img.fill(Qt::transparent);
		QPainter p(&img);
		p.setRenderHint(QPainter::Antialiasing);
		p.scale(S, S);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0xd9, 0xa4, 0x41));
		auto chev = [&](double y) {
			QPolygonF c;
			c << QPointF(2, y + 5) << QPointF(10, y) << QPointF(18, y + 5) << QPointF(18, y + 8) << QPointF(10, y + 3)
			  << QPointF(2, y + 8);
			p.drawPolygon(c);
		};
		if (level == 1) {
			chev(1);
		} else if (level == 2) {
			chev(1);
			chev(7);
		} else {
			QPolygonF star;
			for (int i = 0; i < 10; i++) {
				double a = -M_PI / 2 + i * M_PI / 5, rr = i % 2 ? 1.9 : 4.6;
				star << QPointF(10 + rr * cos(a), 4.6 + rr * sin(a));
			}
			p.drawPolygon(star);
			chev(9.5);
		}
		return img;
	}
	return QImage();
}

/* Chip de la red dibujado a mano */
void paint_chip(QPainter &p, const QRectF &chip, ChipMode mode, const QColor &net, const QFont &f, int plat, double s)
{
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	QPainterPath cp;
	if (mode == CH_SKEW) {
		double sk = chip.height() * 0.21; /* 12 grados */
		QPolygonF poly;
		poly << QPointF(chip.left() + sk, chip.top()) << chip.topRight() << QPointF(chip.right() - sk, chip.bottom())
		     << chip.bottomLeft();
		cp.addPolygon(poly);
		cp.closeSubpath();
	} else {
		cp.addRoundedRect(chip, 3 * s, 3 * s);
	}
	QColor text(255, 255, 255);
	if (mode == CH_NEON) {
		for (int i = 3; i >= 1; i--) {
			p.setPen(QPen(QColor(net.red(), net.green(), net.blue(), 50), i * 2.0 * s));
			p.drawPath(cp);
		}
		p.setPen(QPen(net, 1));
		p.drawPath(cp);
		text = net;
	} else if (mode == CH_HOLO) {
		p.fillPath(cp, rgba(62, 143, 214, 0.25));
		p.setPen(QPen(QColor(0x8c, 0xbf, 0xff), 1));
		p.drawPath(cp);
		text = QColor(0xd7, 0xe9, 0xff);
	} else {
		p.fillPath(cp, net);
	}
	p.setFont(f);
	p.setPen(text);
	p.drawText(chip, Qt::AlignCenter, net_chip[plat]);
	p.restore();
}

struct Doc {
	std::unique_ptr<QTextDocument> doc;
	QPointF at;                   /* donde va dentro de la tarjeta */
	std::vector<int> emote_index; /* que emotes de entrada tiene, en orden */
};

/* Posiciones de los emotes de un documento */
void emote_rects(const Doc &d, int em, std::vector<tc_raster_rect> &rects)
{
	size_t k = 0;
	for (QTextBlock b = d.doc->begin(); b.isValid(); b = b.next()) {
		QTextLayout *lay = b.layout();
		for (auto it = b.begin(); !it.atEnd(); ++it) {
			QTextFragment fr = it.fragment();
			if (!fr.charFormat().isImageFormat())
				continue;
			if (!fr.charFormat().toImageFormat().name().startsWith("em"))
				continue;
			for (int j = 0; j < fr.length() && k < d.emote_index.size(); j++, k++) {
				int rel = fr.position() + j - b.position();
				QTextLine line = lay->lineForTextPosition(rel);
				if (!line.isValid())
					continue;
				qreal x = line.cursorToX(rel);
				qreal y = line.y() + (line.height() - em) / 2.0 + lay->position().y();
				int idx = d.emote_index[k];
				if (idx >= 0 && idx < (int)rects.size())
					rects[idx] = tc_raster_rect{float(d.at.x() + x), float(d.at.y() + y), float(em), float(em)};
			}
		}
	}
}

} // namespace

extern "C" TC_UI_API int tc_raster_card(int abi, const struct tc_raster_in *in, struct tc_raster_out *out)
{
	if (abi != TC_RASTER_ABI || !in || !out || !in->style)
		return 0;
	memset(out, 0, sizeof(*out));
	const tc_raster_style &st = *in->style;
	const char *bg = st.background && *st.background ? st.background : "placa";
	const int plat = in->platform >= 0 && in->platform < TC_PLATFORM_COUNT ? in->platform : 0;
	const std::string text = in->text ? in->text : "";
	const Look k = look_for(st.id);
	const int user_px = st.font_px > 6 ? st.font_px : 17;
	const double s = user_px / 17.0; /* escala general */
	const int px = std::max(8, int(std::lround(k.tam * s)));
	const double es = px / 17.0; /* escala del estilo */
	const QColor net = net_color[plat];
	const bool ventana = is(bg, "ventana") && !k.visor && !k.one_line;
	const bool arcade = is(bg, "arcade") && !k.visor;
	const bool event = in->label && *in->label;
	const QColor bar_col = argb(in->label_color ? in->label_color : 0xFF3E8FD6);
	Pad pad = pad_for(bg, k);
	pad.l *= es;
	pad.t *= es;
	pad.r *= es;
	pad.b *= es;

	/* ---- colores y letras ---- */
	QColor name_col = lighten(net, 0.3);
	switch (k.name) {
	case NM_GLOW:
	case NM_VISOR:
		name_col = QColor(255, 255, 255);
		break;
	case NM_BONE:
		name_col = QColor(0xec, 0xe6, 0xda);
		break;
	case NM_NET75:
		name_col = lighten(net, 0.25);
		break;
	case NM_HOLO:
		name_col = QColor(0x8c, 0xbf, 0xff);
		break;
	default:
		break;
	}
	if (in->color && *in->color && plat == TC_TWITCH && (k.name == NM_NET || k.name == NM_PLAIN || k.name == NM_NET75)) {
		QColor uc(QString::fromUtf8(in->color));
		if (uc.isValid())
			name_col = readable(uc);
	}
	if (is(bg, "horizonte") && k.name == NM_NET)
		name_col = QColor(0xff, 0xd0, 0xdc);
	if (is(bg, "malecon") && k.name == NM_NET)
		name_col = QColor(0xff, 0xf3, 0xd6);
	if (arcade)
		name_col = lighten(net, 0.3);

	QFont body(k.body);
	body.setPixelSize(std::max(7, int(px * k.text_scale)));
	body.setBold(k.text_bold);
	QFont chipf("Inter");
	chipf.setPixelSize(std::max(7, int(px * 0.58)));
	chipf.setBold(true);
	QFont labelf(k.label_font);
	labelf.setPixelSize(std::max(7, int(px * 0.62)));
	labelf.setBold(k.label_font == "Oswald");
	labelf.setLetterSpacing(QFont::AbsoluteSpacing, px * (k.label_font == "Oswald" ? 0.075 : 0.04));
	QColor label_col = lighten(bar_col, 0.35);
	if (k.label_override.isValid())
		label_col = k.label_override;
	if (arcade)
		label_col = lighten(net, 0.3);

	/* ---- piezas en HTML ---- */
	auto name_html = [&](double scale) {
		int npx = std::max(7, int(px * scale * (arcade ? 0.6 : 1.0)));
		QString style = QString("color:%1;font-size:%2px;").arg(name_col.name()).arg(npx);
		if (arcade)
			style += "font-family:'Press Start 2P';font-weight:400;";
		else if (is(bg, "malecon") && k.name == NM_NET)
			style += "font-family:'Oswald';font-style:italic;font-weight:700;";
		else if (!k.name_font.isEmpty())
			style += QString("font-family:'%1';font-weight:%2;").arg(k.name_font, k.name == NM_PLAIN ? "400" : "700");
		else
			style += "font-weight:600;";
		if (k.name_spacing > 0)
			style += QString("letter-spacing:%1px;").arg(k.name_spacing * npx, 0, 'f', 1);
		if (k.visor)
			style += "text-decoration:underline;";
		QString user = QString::fromUtf8(in->user ? in->user : "");
		if (k.name_upper)
			user = user.toUpper();
		QString h = QString("<span style=\"%1\">%2</span>").arg(style, user.toHtmlEscaped());
		if (!k.name_suffix.isEmpty())
			h += QString("<span style=\"color:%1;\">%2</span>")
				     .arg(k.chip == CH_BRACKETS ? QString("#7d8896") : name_col.name(), k.name_suffix.toHtmlEscaped());
		return h;
	};
	auto badges_html = [&](bool hidden = false) {
		QString h;
		if (k.mark == MK_CHEVRON)
			return h; /* Escuadra: galones en lugar de distintivos */
		if (in->flags & TC_F_OWNER)
			h += "<span style=\"color:#cf4655;\">&#x265B;</span>&nbsp;";
		else if (in->flags & TC_F_MOD)
			h += "<span style=\"color:#3e8fd6;\">&#x25C6;</span>&nbsp;";
		else if (in->flags & TC_F_VIP)
			h += "<span style=\"color:#d65bb5;\">&#x25C7;</span>&nbsp;";
		if (in->flags & TC_F_SUB)
			h += "<span style=\"color:#e9b949;\">&#x2605;</span>&nbsp;";
		if (hidden)
			h.replace(QRegularExpression("color:#[0-9a-f]{6}"), "color:transparent");
		return h;
	};
	auto label_html = [&]() {
		QString lab = QString::fromUtf8(in->label).toUpper();
		return QString("<span style=\"font-family:'%1';font-size:%2px;font-weight:%3;color:%4;\">%5%6</span>")
			.arg(k.label_font)
			.arg(labelf.pixelSize())
			.arg(k.label_font == "Oswald" ? 700 : 400)
			.arg(label_col.name())
			.arg(k.label_prefix.toHtmlEscaped(), lab.toHtmlEscaped());
	};
	const int em = int(px * (k.one_line ? 1.2 : 1.4) * k.text_scale);
	QImage blank(em, em, QImage::Format_ARGB32_Premultiplied);
	blank.fill(Qt::transparent);
	auto text_html = [&](Doc &d) {
		QString h;
		size_t pos = 0;
		const int ne = in->emotes ? in->num_emotes : 0;
		for (int i = 0; i <= ne; i++) {
			size_t s0 = i < ne ? in->emotes[i].start : text.size();
			if (s0 > pos && s0 <= text.size()) {
				QString part = QString::fromUtf8(text.substr(pos, s0 - pos).c_str());
				if (k.text_upper)
					part = part.toUpper();
				h += part.toHtmlEscaped();
			}
			if (i == ne)
				break;
			QString res = QString("em%1").arg(i);
			d.doc->addResource(QTextDocument::ImageResource, QUrl(res), blank);
			h += QString("<img src=\"%1\" width=\"%2\" height=\"%2\" style=\"vertical-align:middle\">").arg(res).arg(em);
			d.emote_index.push_back(i);
			pos = in->emotes[i].start + in->emotes[i].len;
		}
		if (in->amount && *in->amount && !event)
			h += QString("&nbsp;<span style=\"color:#e9b949;font-weight:600;\">%1</span>").arg(esc(in->amount));
		return h;
	};
	QImage mark_img = mark_image(k.mark, in->flags, net, px);
	auto new_doc = [&](Doc &d) {
		d.doc.reset(new QTextDocument());
		d.doc->setDocumentMargin(0);
		d.doc->setDefaultFont(body);
		d.doc->setDefaultStyleSheet(QString("p { color: %1; }").arg(k.text.name()));
		if (k.one_line) {
			QTextOption o = d.doc->defaultTextOption();
			o.setWrapMode(QTextOption::NoWrap);
			d.doc->setDefaultTextOption(o);
		}
		if (!mark_img.isNull())
			d.doc->addResource(QTextDocument::ImageResource, QUrl("mk"), mark_img);
	};
	QString mark_html;
	if (!mark_img.isNull())
		mark_html = "<img src=\"mk\" style=\"vertical-align:middle\">&nbsp;";

	/* chip: dibujado (con hueco al principio) o como texto [TW] */
	const bool chip_drawn = k.chip != CH_BRACKETS && k.chip != CH_AMBER;
	QString chip_text;
	if (k.chip == CH_BRACKETS)
		chip_text = QString("<span style=\"color:%1;font-size:%2px;\">[%3]</span>&nbsp;")
				    .arg(lighten(net, 0.3).name())
				    .arg(int(px * (ventana ? 0.78 : 1.0)))
				    .arg(net_chip[plat]);
	else if (k.chip == CH_AMBER)
		chip_text = QString("<span style=\"font-family:'Share Tech Mono';color:#d9a441;font-size:%1px;\">[%2]</span>&nbsp;")
				    .arg(int(px * 0.8))
				    .arg(net_chip[plat]);
	QString time_html;
	if (k.show_time && !ventana && in->time && *in->time)
		time_html = QString("<span style=\"color:#7d8896;\">[%1]</span>&nbsp;").arg(QString::fromUtf8(in->time).toHtmlEscaped());

	QFontMetrics cfm(chipf);
	const double chip_w = cfm.horizontalAdvance("TW") + 0.9 * chipf.pixelSize() + 2;
	const double chip_h = chipf.pixelSize() * 1.64;
	const double line_h = px * k.line * k.text_scale;
	const double avatar_d = k.avatar ? 30 * s : 0;
	const double avatar_gap = k.avatar ? 8 * s : 0;
	const int max_w = is(st.id, "teletipo") ? 4000 : st.width;
	const double label_h = event && !k.label_inline ? labelf.pixelSize() * 1.2 + 3 * es : 0;
	const double inner_w = std::max(40.0, max_w - avatar_d - avatar_gap - pad.l - pad.r);

	/* ventana: barra de titulo con marcas, nombre, red y hora */
	double title_h = 0;
	Doc title;
	if (ventana) {
		new_doc(title);
		title.doc->setHtml("<p>" + chip_text + badges_html() + mark_html + name_html(0.78) + "</p>");
		QTextOption o = title.doc->defaultTextOption();
		o.setWrapMode(QTextOption::NoWrap);
		title.doc->setDefaultTextOption(o);
		title.doc->setTextWidth(-1);
		title_h = title.doc->size().height() + 8 * es;
	}

	Doc head, main;
	new_doc(main);
	QString mh;
	if (event && k.label_inline)
		mh += label_html() + "&nbsp;&nbsp;";
	if (k.header_block && !ventana) {
		new_doc(head);
		head.doc->setHtml("<p>" + time_html + chip_text + badges_html() + mark_html + name_html(k.header_scale) + "</p>");
		mh += text_html(main);
	} else if (ventana) {
		mh += text_html(main);
	} else {
		mh += time_html + chip_text + badges_html() + mark_html + name_html(1.0) + "&nbsp;&nbsp;" + text_html(main);
	}
	main.doc->setHtml("<p>" + mh + "</p>");
	{
		QTextBlockFormat bf;
		bf.setLineHeight(line_h, QTextBlockFormat::FixedHeight);
		if (chip_drawn && !k.header_block && !ventana)
			bf.setTextIndent(chip_w + 6 * es);
		QTextCursor cur(main.doc.get());
		cur.select(QTextCursor::Document);
		cur.mergeBlockFormat(bf);
	}
	if (k.one_line) {
		main.doc->setTextWidth(-1);
	} else {
		main.doc->setTextWidth(inner_w);
		main.doc->setTextWidth(std::min<qreal>(inner_w, main.doc->idealWidth() + 2));
	}
	double head_w = 0, head_h = 0;
	if (head.doc) {
		if (chip_drawn) {
			QTextBlockFormat hf;
			hf.setTextIndent(chip_w + 6 * es);
			QTextCursor cur(head.doc.get());
			cur.select(QTextCursor::Document);
			cur.mergeBlockFormat(hf);
		}
		head.doc->setTextWidth(inner_w);
		head.doc->setTextWidth(std::min<qreal>(inner_w, head.doc->idealWidth() + 2));
		head_w = head.doc->size().width();
		head_h = head.doc->size().height() + 1 * es;
	}

	/* recorte de una linea (Rafaga) */
	double main_w = main.doc->size().width(), main_h = k.one_line ? line_h : main.doc->size().height();
	bool cut = false;
	if (k.one_line && main_w > inner_w) {
		main_w = inner_w;
		cut = true;
	}

	/* ---- medidas de la tarjeta ---- */
	double content_w = std::max(main_w, head_w);
	double box_w = content_w + pad.l + pad.r;
	double box_h = main_h + head_h + label_h + pad.t + pad.b;
	if (ventana) {
		box_w = std::max(content_w + 20 * es, title.doc->size().width() + 9 * es + 30 * es + (chip_drawn ? chip_w : 0) +
							      (in->time && *in->time ? 64 * es : 12 * es));
		box_h = title_h + main_h + 13 * es;
	}
	box_w = std::max(box_w, (chip_drawn ? chip_w : 0) + pad.l + pad.r + 20 * es);
	box_w = std::min(box_w, (double)max_w - avatar_d - avatar_gap);
	const int W = std::max(8, int(std::ceil(avatar_d + avatar_gap + box_w)) + 1);
	const double above = ventana ? label_h : 0; /* Ventana: rotulo encima de la ventana */
	const int H = std::max(8, int(std::ceil(std::max(box_h + above, avatar_d))) + 1);
	const QRectF box(avatar_d + avatar_gap, H - 1 - box_h, box_w, box_h);

	QImage img(W, H, QImage::Format_ARGB32_Premultiplied);
	img.fill(Qt::transparent);
	QImage layer(W, H, QImage::Format_ARGB32_Premultiplied); /* textos (para halos y sombras) */
	layer.fill(Qt::transparent);
	{
		QPainter p(&img);
		p.setRenderHint(QPainter::Antialiasing);
		paint_bg(p, bg, box, net, k, es, st.bg);
		if (ventana) {
			QPainterPath tp;
			tp.addRoundedRect(QRectF(box.left(), box.top(), box.width(), title_h + 6 * es), 6 * es, 6 * es);
			p.save();
			p.setClipRect(QRectF(box.left(), box.top(), box.width(), title_h));
			p.fillPath(tp, QColor(0x11, 0x16, 0x1d));
			p.restore();
			p.fillRect(QRectF(box.left(), box.top() + title_h, box.width(), 1), QColor(0x26, 0x30, 0x41));
			double sq = 7 * es, mx = box.left() + 9 * es, my = box.top() + (title_h - sq) / 2;
			p.fillRect(QRectF(mx, my, sq, sq), QColor(0xcf, 0x46, 0x55));
			p.fillRect(QRectF(mx + 11 * es, my, sq, sq), QColor(0x3e, 0x8f, 0xd6));
			p.fillRect(QRectF(mx + 22 * es, my, sq, sq), QColor(0x4a, 0x55, 0x66));
			if (in->time && *in->time) {
				QFont tf(k.show_time ? k.body : QString("Inter"));
				tf.setPixelSize(std::max(7, int(px * 0.7)));
				p.setFont(tf);
				p.setPen(QColor(0x7d, 0x88, 0x96));
				p.drawText(QRectF(box.left(), box.top(), box.width() - 9 * es, title_h), Qt::AlignRight | Qt::AlignVCenter,
					   k.show_time ? "[" + QString::fromUtf8(in->time) + "]" : QString::fromUtf8(in->time));
			}
		}
		if (event) { /* barra de evento */
			if (ventana)
				p.fillRect(QRectF(box.left(), 0, 3 * es, H), bar_col);
			else
				p.fillRect(QRectF(box.left(), box.top(), 3 * es, box.height()), bar_col);
		}
		if (k.avatar) { /* avatar con la inicial */
			QRectF av(0, H - 1 - avatar_d, avatar_d, avatar_d);
			p.setPen(Qt::NoPen);
			p.setBrush(net);
			p.drawEllipse(av);
			QFont af("Inter");
			af.setPixelSize(std::max(7, int(14 * s)));
			af.setBold(true);
			p.setFont(af);
			p.setPen(Qt::white);
			QString user = QString::fromUtf8(in->user ? in->user : "");
			p.drawText(av, Qt::AlignCenter, user.isEmpty() ? QString("?") : user.left(1).toUpper());
		}
	}

	/* ---- textos en la capa ---- */
	double x0 = box.left() + pad.l, y = box.top() + pad.t;
	if (ventana) {
		x0 = box.left() + 10 * es;
		y = box.top() + title_h + 6 * es;
	}
	{
		QPainter p(&layer);
		p.setRenderHint(QPainter::Antialiasing);
		p.setRenderHint(QPainter::TextAntialiasing);
		if (ventana) {
			double tx = box.left() + 9 * es + 30 * es, th = title.doc->size().height();
			double ty = box.top() + (title_h - th) / 2;
			if (chip_drawn) {
				QRectF chip(tx, box.top() + (title_h - chip_h * 0.85) / 2, chip_w * 0.85, chip_h * 0.85);
				QFont cf = chipf;
				cf.setPixelSize(std::max(7, int(chipf.pixelSize() * 0.85)));
				paint_chip(p, chip, k.chip, net, cf, plat, es);
				tx += chip_w * 0.85 + 5 * es;
			}
			p.save();
			p.translate(tx, ty);
			title.doc->drawContents(&p);
			p.restore();
		}
		if (event && !k.label_inline) {
			p.setFont(labelf);
			p.setPen(label_col);
			double ly = ventana ? 0 : y;
			p.drawText(QPointF(ventana ? box.left() + 8 * es : x0, ly + labelf.pixelSize()),
				   k.label_prefix + QString::fromUtf8(in->label).toUpper());
			if (!ventana)
				y += label_h;
		}
		auto draw_chip_at = [&](double cy, double lh) {
			if (!chip_drawn)
				return;
			QRectF chip(x0, cy + (lh - chip_h) / 2.0, chip_w, chip_h);
			paint_chip(p, chip, k.chip, net, chipf, plat, es);
		};
		if (head.doc) {
			draw_chip_at(y, head.doc->size().height());
			p.save();
			p.translate(x0, y);
			head.doc->drawContents(&p);
			p.restore();
			head.at = QPointF(x0, y);
			y += head_h;
		} else if (!ventana) {
			draw_chip_at(y, line_h);
		}
		p.save();
		p.translate(x0, y);
		if (cut)
			p.setClipRect(QRectF(0, -2, main_w - px * 0.9, main_h + 4));
		main.doc->drawContents(&p);
		p.restore();
		if (cut) {
			p.setFont(body);
			p.setPen(k.text);
			p.drawText(QPointF(x0 + main_w - px * 0.85, y + line_h * 0.72), QString::fromUtf8("…"));
		}
		main.at = QPointF(x0, y);
	}

	/* ---- efectos de texto y composicion ---- */
	{
		QPainter p(&img);
		auto glow = [&](const QColor &c, int radius, double strength) {
			QImage g = tinted(layer, c);
			blur(g, radius);
			p.setOpacity(strength);
			p.drawImage(0, 0, g);
			p.setOpacity(1);
		};
		if (is(bg, "sin") && !k.visor) {
			glow(QColor(0, 0, 0), std::max(2, int(3 * es)), 1.0);
			glow(QColor(0, 0, 0), 1, 0.9);
		}
		if (k.fx == FX_NEON)
			glow(QColor(62, 143, 214), std::max(2, int(4 * es)), 0.9);
		if (k.fx == FX_HOLO)
			glow(QColor(62, 143, 214), std::max(2, int(3 * es)), 1.0);
		if ((is(bg, "horizonte") || is(bg, "malecon") || is(bg, "metropolis")) && !k.visor)
			glow(QColor(20, 5, 20), std::max(1, int(2 * es)), 0.8);
		if (is(bg, "interferencia") && !k.visor) {
			p.drawImage(QPointF(-1.5 * es, 0), tinted(layer, QColor(207, 70, 85, 217)));
			p.drawImage(QPointF(1.5 * es, 0), tinted(layer, QColor(62, 143, 214, 217)));
		}
		if (k.name == NM_GLOW) {
			/* halo del color de la red solo en el nombre: mismo texto con
			 * todo lo demas transparente */
			Doc g;
			new_doc(g);
			g.doc->setHtml("<p>" + badges_html(true) + name_html(1.0) + "</p>");
			QTextBlockFormat bf;
			bf.setLineHeight(line_h, QTextBlockFormat::FixedHeight);
			if (chip_drawn && !k.header_block)
				bf.setTextIndent(chip_w + 6 * es);
			QTextCursor cur(g.doc.get());
			cur.select(QTextCursor::Document);
			cur.mergeBlockFormat(bf);
			g.doc->setTextWidth(main.doc->textWidth());
			QImage gl(W, H, QImage::Format_ARGB32_Premultiplied);
			gl.fill(Qt::transparent);
			{
				QPainter gp(&gl);
				gp.setRenderHint(QPainter::TextAntialiasing);
				gp.translate(main.at);
				g.doc->drawContents(&gp);
			}
			QImage g1 = tinted(gl, net), g2 = g1.copy();
			blur(g1, std::max(2, int(7 * es)));
			blur(g2, std::max(1, int(3 * es)));
			p.drawImage(0, 0, g1);
			p.drawImage(0, 0, g1);
			p.drawImage(0, 0, g2);
		}
		p.drawImage(0, 0, layer);
	}

	/* ---- emotes ---- */
	const int ne = in->emotes ? in->num_emotes : 0;
	std::vector<tc_raster_rect> rects(ne, tc_raster_rect{0, 0, 0, 0});
	emote_rects(main, em, rects);
	if (cut) /* lo que queda fuera de la linea no se pinta */
		for (auto &r : rects)
			if (r.x + r.w > main.at.x() + main_w - px * 0.9)
				r = tc_raster_rect{0, 0, 0, 0};

	/* a RGBA (lo que espera la textura de OBS) */
	QImage outimg = img.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
	out->width = outimg.width();
	out->height = outimg.height();
	out->stride = outimg.width() * 4;
	out->rgba = (uint8_t *)malloc((size_t)out->stride * out->height);
	if (!out->rgba)
		return 0;
	for (int yy = 0; yy < out->height; yy++)
		memcpy(out->rgba + (size_t)yy * out->stride, outimg.constScanLine(yy), (size_t)out->stride);
	if (ne > 0) {
		out->emotes = (tc_raster_rect *)malloc(sizeof(tc_raster_rect) * ne);
		if (out->emotes) {
			memcpy(out->emotes, rects.data(), sizeof(tc_raster_rect) * ne);
			out->num_emotes = ne;
		}
	}
	return 1;
}

/* Barra de espectadores: rotulo + total y, al lado, el chip de cada red con
 * los suyos. Con los colores y chips del estilo elegido. */
extern "C" TC_UI_API int tc_raster_viewers(int abi, const struct tc_raster_viewers_in *in, struct tc_raster_out *out)
{
	if (abi != TC_RASTER_ABI || !in || !out || !in->style)
		return 0;
	memset(out, 0, sizeof(*out));
	const tc_raster_style &st = *in->style;
	const Look k = look_for(st.id);
	const double s = (st.font_px > 6 ? st.font_px : 17) / 17.0;
	const int px = std::max(8, int(std::lround(17 * s)));
	const QString sep = QString::fromUtf8(in->thousands && *in->thousands ? in->thousands : ".");
	auto num = [&](long long n) {
		if (n < 0)
			return QString::fromUtf8("—");
		QString d = QString::number(n), r;
		for (int i = 0; i < d.size(); i++) {
			if (i && (d.size() - i) % 3 == 0)
				r += sep;
			r += d[i];
		}
		return r;
	};
	QFont labelf(k.label_font);
	labelf.setPixelSize(std::max(7, int(px * 0.62)));
	labelf.setBold(k.label_font == "Oswald");
	labelf.setLetterSpacing(QFont::AbsoluteSpacing, px * 0.075);
	QFont bigf(k.body);
	bigf.setPixelSize(std::max(8, int(px * 1.15)));
	bigf.setBold(true);
	QFont numf(k.body);
	numf.setPixelSize(px);
	numf.setBold(true);
	QFont chipf("Inter");
	chipf.setPixelSize(std::max(7, int(px * 0.58)));
	chipf.setBold(true);

	const QString label = QString::fromUtf8(in->label ? in->label : "").toUpper();
	const QString total = num(in->total);
	QFontMetricsF ml(labelf), mb(bigf), mn(numf);
	const double pad_x = 14 * s, h = std::ceil(px * 2.2), chip_w = px * 1.45, chip_h = px * 1.0, gap = 9 * s;
	const double dot = px * 0.42;
	double w = pad_x + dot + 7 * s + ml.horizontalAdvance(label) + 8 * s + mb.horizontalAdvance(total);
	for (int i = 0; i < TC_PLATFORM_COUNT; i++)
		if (in->per[i] != -1)
			w += 2 * gap + chip_w + 6 * s + mn.horizontalAdvance(num(in->per[i]));
	w += pad_x;
	const int W = int(std::ceil(w)) + 2, H = int(h) + 2;
	QImage img(W, H, QImage::Format_ARGB32_Premultiplied);
	img.fill(Qt::transparent);
	QPainter p(&img);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::TextAntialiasing);
	const QRectF r(1, 1, W - 2, H - 2);
	QColor bg = argb(st.bg ? st.bg : 0xE011161D);
	if (k.visor)
		bg = QColor(0, 0, 0, 235);
	const double rad = std::min(r.height() / 2, std::max(2.0, st.radius * 1.0));
	p.setPen(QPen(QColor(255, 255, 255, 28), 1));
	p.setBrush(bg);
	p.drawRoundedRect(r, rad, rad);
	/* franja de dos colores abajo (rojo/azul DarthPoti) */
	p.setPen(Qt::NoPen);
	p.fillRect(QRectF(r.left() + rad, r.bottom() - 2 * s, (r.width() - 2 * rad) / 2, 2 * s), QColor(0xcf, 0x46, 0x55));
	p.fillRect(QRectF(r.center().x(), r.bottom() - 2 * s, (r.width() - 2 * rad) / 2, 2 * s), QColor(0x3e, 0x8f, 0xd6));

	double x = r.left() + pad_x;
	const double cy = r.center().y() - 1 * s;
	p.setBrush(QColor(0xe8, 0x3b, 0x4f)); /* punto rojo de "en directo" */
	p.drawEllipse(QPointF(x + dot / 2, cy), dot / 2, dot / 2);
	x += dot + 7 * s;
	const QColor text = k.text.isValid() ? k.text : QColor(0xe6, 0xeb, 0xf0);
	p.setFont(labelf);
	p.setPen(QColor(text.red(), text.green(), text.blue(), 190));
	p.drawText(QRectF(x, r.top(), ml.horizontalAdvance(label) + 2, r.height() - 2 * s), Qt::AlignVCenter | Qt::AlignLeft, label);
	x += ml.horizontalAdvance(label) + 8 * s;
	p.setFont(bigf);
	p.setPen(text);
	p.drawText(QRectF(x, r.top(), mb.horizontalAdvance(total) + 2, r.height() - 2 * s), Qt::AlignVCenter | Qt::AlignLeft, total);
	x += mb.horizontalAdvance(total);
	for (int i = 0; i < TC_PLATFORM_COUNT; i++) {
		if (in->per[i] == -1)
			continue;
		x += gap;
		p.setPen(QPen(QColor(255, 255, 255, 40), 1));
		p.drawLine(QPointF(x, cy - px * 0.45), QPointF(x, cy + px * 0.45));
		x += gap;
		paint_chip(p, QRectF(x, cy - chip_h / 2, chip_w, chip_h), k.chip == CH_NEON || k.chip == CH_HOLO ? k.chip : CH_FILLED,
			   net_color[i], chipf, i, s);
		x += chip_w + 6 * s;
		const QString n = num(in->per[i]);
		p.setFont(numf);
		p.setPen(text);
		p.drawText(QRectF(x, r.top(), mn.horizontalAdvance(n) + 2, r.height() - 2 * s), Qt::AlignVCenter | Qt::AlignLeft, n);
		x += mn.horizontalAdvance(n);
	}
	p.end();
	QImage outimg = img.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
	out->width = outimg.width();
	out->height = outimg.height();
	out->stride = outimg.width() * 4;
	out->rgba = (uint8_t *)malloc((size_t)out->stride * out->height);
	if (!out->rgba)
		return 0;
	for (int yy = 0; yy < out->height; yy++)
		memcpy(out->rgba + (size_t)yy * out->stride, outimg.constScanLine(yy), (size_t)out->stride);
	return 1;
}

/* Copia una imagen a la salida en C (RGBA premultiplicado) */
static int image_out(const QImage &img, struct tc_raster_out *out)
{
	QImage outimg = img.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
	out->width = outimg.width();
	out->height = outimg.height();
	out->stride = outimg.width() * 4;
	out->rgba = (uint8_t *)malloc((size_t)out->stride * out->height);
	if (!out->rgba)
		return 0;
	for (int yy = 0; yy < out->height; yy++)
		memcpy(out->rgba + (size_t)yy * out->stride, outimg.constScanLine(yy), (size_t)out->stride);
	return 1;
}

extern "C" TC_UI_API int tc_raster_poll(int abi, const struct tc_raster_poll_in *in, struct tc_raster_out *out)
{
	if (abi != TC_RASTER_ABI || !in || !out || !in->style)
		return 0;
	memset(out, 0, sizeof(*out));
	const tc_raster_style &st = *in->style;
	const Look k = look_for(st.id);
	const double s = (st.font_px > 6 ? st.font_px : 17) / 17.0;
	const int px = std::max(8, int(std::lround(17 * s)));
	const int n = std::clamp(in->num_options, 0, 6);
	const double W = std::max(220.0, (double)(in->width > 0 ? in->width : 520));
	const double pad = 16 * s, gap = 8 * s, bar_h = std::ceil(px * 2.0);
	const QColor text = k.text.isValid() ? k.text : QColor(0xe6, 0xeb, 0xf0);

	QFont labelf(k.label_font);
	labelf.setPixelSize(std::max(7, int(px * 0.66)));
	labelf.setBold(k.label_font == "Oswald");
	labelf.setLetterSpacing(QFont::AbsoluteSpacing, px * 0.08);
	QFont qf(k.body);
	qf.setPixelSize(std::max(8, int(px * 1.12)));
	qf.setBold(true);
	QFont of(k.body);
	of.setPixelSize(px);
	of.setBold(k.text_bold);
	QFont pf(k.body);
	pf.setPixelSize(px);
	pf.setBold(true);
	QFont numf("Inter");
	numf.setPixelSize(std::max(7, int(px * 0.7)));
	numf.setBold(true);
	QFont footf(k.body);
	footf.setPixelSize(std::max(7, int(px * 0.78)));

	QFontMetricsF ml(labelf), mq(qf), mf(footf);
	const QString question = QString::fromUtf8(in->question ? in->question : "");
	const double inner = W - 2 * pad;
	const QRectF qbr = mq.boundingRect(QRectF(0, 0, inner, 10000), Qt::TextWordWrap, question);
	const double head_h = ml.height() + 4 * s;
	const double q_h = question.isEmpty() ? 0 : qbr.height() + 6 * s;
	const double foot_h = mf.height() + 6 * s;
	const double H = pad + head_h + q_h + n * (bar_h + gap) + foot_h + pad * 0.6;
	const int IW = int(std::ceil(W)) + 2, IH = int(std::ceil(H)) + 2;
	QImage img(IW, IH, QImage::Format_ARGB32_Premultiplied);
	img.fill(Qt::transparent);
	QPainter p(&img);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::TextAntialiasing);
	const QRectF r(1, 1, IW - 2, IH - 2);
	QColor bg = argb(st.bg ? st.bg : 0xE011161D);
	if (k.visor)
		bg = QColor(0, 0, 0, 235);
	const double rad = std::max(2.0, st.radius * s);
	p.setPen(QPen(QColor(255, 255, 255, 28), 1));
	p.setBrush(bg);
	p.drawRoundedRect(r, rad, rad);
	p.setPen(Qt::NoPen);
	/* franja roja/azul arriba (DarthPoti), dentro de la tarjeta */
	{
		QPainterPath card;
		card.addRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), rad, rad);
		p.save();
		p.setClipPath(card);
		p.fillRect(QRectF(r.left(), r.top(), r.width() / 2, 3 * s), QColor(0xcf, 0x46, 0x55));
		p.fillRect(QRectF(r.center().x(), r.top(), r.width() / 2, 3 * s), QColor(0x3e, 0x8f, 0xd6));
		p.restore();
	}

	double y = r.top() + pad;
	const double x0 = r.left() + pad;
	/* rotulo ENCUESTA + votos totales a la derecha */
	p.setFont(labelf);
	p.setPen(QColor(0x3e, 0x8f, 0xd6));
	const QString title = QString::fromUtf8(in->title ? in->title : "").toUpper();
	p.drawText(QRectF(x0, y, inner, ml.height()), Qt::AlignLeft | Qt::AlignVCenter, title);
	p.setPen(QColor(text.red(), text.green(), text.blue(), 170));
	const QString tim = QString::fromUtf8(in->timer ? in->timer : "");
	p.drawText(QRectF(x0, y, inner, ml.height()), Qt::AlignRight | Qt::AlignVCenter, tim);
	y += head_h;
	if (!question.isEmpty()) {
		p.setFont(qf);
		p.setPen(text);
		p.drawText(QRectF(x0, y, inner, qbr.height() + 2), Qt::TextWordWrap | Qt::AlignLeft, question);
		y += q_h;
	}
	for (int i = 0; i < n; i++) {
		const QRectF bar(x0, y, inner, bar_h);
		const double br = std::min(bar_h / 2, std::max(2.0, st.radius * s * 0.8));
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(255, 255, 255, 18));
		p.drawRoundedRect(bar, br, br);
		/* relleno: un tramo por red, con su color */
		const double f = std::clamp((double)in->frac[i], 0.0, 1.0);
		int ov = 0;
		for (int j = 0; j < TC_PLATFORM_COUNT; j++)
			ov += std::max(0, in->votes[i][j]);
		if (f > 0.001) {
			QPainterPath clip;
			clip.addRoundedRect(QRectF(bar.left(), bar.top(), bar.width() * f, bar.height()), br, br);
			p.save();
			p.setClipPath(clip);
			double x = bar.left();
			for (int j = 0; j < TC_PLATFORM_COUNT; j++) {
				if (in->votes[i][j] <= 0 || ov <= 0)
					continue;
				const double w = bar.width() * f * in->votes[i][j] / ov;
				QColor c = net_color[j];
				c.setAlpha(i == in->winner ? 235 : 190);
				p.fillRect(QRectF(x, bar.top(), w + 0.5, bar.height()), c);
				x += w;
			}
			p.restore();
		}
		if (i == in->winner) {
			p.setBrush(Qt::NoBrush);
			p.setPen(QPen(QColor(0xe9, 0xb9, 0x49), std::max(1.0, 2 * s)));
			p.drawRoundedRect(bar.adjusted(1, 1, -1, -1), br, br);
		}
		/* numero de la opcion */
		const double nd = bar_h * 0.72;
		const QRectF numr(bar.left() + (bar_h - nd) / 2, bar.top() + (bar_h - nd) / 2, nd, nd);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0, 0, 0, 120));
		p.drawRoundedRect(numr, nd * 0.3, nd * 0.3);
		p.setFont(numf);
		p.setPen(QColor(255, 255, 255));
		p.drawText(numr, Qt::AlignCenter, QString::number(i + 1));
		/* porcentaje y votos a la derecha, texto de la opcion a la izquierda */
		const int pct = in->total > 0 ? int(std::lround(100.0 * ov / in->total)) : 0;
		const QString right = QString("%1%").arg(pct);
		p.setFont(pf);
		const double rw = QFontMetricsF(pf).horizontalAdvance(right) + 4;
		p.setPen(QColor(255, 255, 255));
		p.drawText(QRectF(bar.right() - rw - 10 * s, bar.top(), rw, bar.height()), Qt::AlignRight | Qt::AlignVCenter, right);
		p.setFont(of);
		const double tx = numr.right() + 9 * s, tw = bar.right() - rw - 18 * s - tx;
		const QString opt = QFontMetricsF(of).elidedText(QString::fromUtf8(in->options[i] ? in->options[i] : ""),
								  Qt::ElideRight, tw);
		/* sombra suave para que se lea sobre cualquier color */
		p.setPen(QColor(0, 0, 0, 140));
		p.drawText(QRectF(tx + 1, bar.top() + 1, tw, bar.height()), Qt::AlignLeft | Qt::AlignVCenter, opt);
		p.setPen(QColor(255, 255, 255));
		p.drawText(QRectF(tx, bar.top(), tw, bar.height()), Qt::AlignLeft | Qt::AlignVCenter, opt);
		y += bar_h + gap;
	}
	/* pie: como se vota (o «Resultados») y votos totales */
	p.setFont(footf);
	p.setPen(QColor(text.red(), text.green(), text.blue(), 170));
	const QString foot = QString::fromUtf8(in->footer ? in->footer : "");
	p.drawText(QRectF(x0, y, inner, mf.height() + 2), Qt::AlignLeft | Qt::AlignVCenter,
		   mf.elidedText(foot, Qt::ElideRight, inner * 0.72));
	p.drawText(QRectF(x0, y, inner, mf.height() + 2), Qt::AlignRight | Qt::AlignVCenter,
		   QString::fromUtf8(in->votes_text ? in->votes_text : ""));
	p.end();
	return image_out(img, out);
}

extern "C" TC_UI_API void tc_raster_free(struct tc_raster_out *out)
{
	if (!out)
		return;
	free(out->rgba);
	free(out->emotes);
	memset(out, 0, sizeof(*out));
}

extern "C" TC_UI_API int tc_raster_load_fonts(int abi, const char *dir)
{
	if (abi != TC_RASTER_ABI || !dir)
		return 0;
	QDir d(QString::fromUtf8(dir));
	int n = 0;
	for (const QString &f : d.entryList({"*.ttf", "*.otf"}))
		if (QFontDatabase::addApplicationFont(d.filePath(f)) >= 0)
			n++;
	return n;
}
