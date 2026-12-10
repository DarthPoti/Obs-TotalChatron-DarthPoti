/* TotalChatron by DarthPoti - dibujo de tarjetas de chat con Qt
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Cada mensaje se dibuja UNA vez como tarjeta (QPainter sobre QImage) en
 * el hilo de dibujo de la fuente. No usa libobs: en Windows va en
 * totalchatron-ui.dll. Estilo Tactico + fondo Placa (fase 0). */
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QTextDocument>
#include <QTextBlock>
#include <QTextLayout>
#include <QTextCursor>
#include <QAbstractTextDocumentLayout>
#include <QFontDatabase>
#include <QDir>
#include <QUrl>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "chat.h"
#include "raster-api.h"

static const QColor net_color[TC_PLATFORM_COUNT] = {QColor(0x8b, 0x6f, 0xd6), QColor(0x53, 0xb2, 0x5d),
						     QColor(0xd6, 0x52, 0x52), QColor(0x4f, 0xc1, 0xbb)};
static const char *net_chip[TC_PLATFORM_COUNT] = {"TW", "KK", "YT", "TT"};

static QColor lighten(const QColor &c, double k)
{
	return QColor(int(c.red() + (255 - c.red()) * k), int(c.green() + (255 - c.green()) * k),
		      int(c.blue() + (255 - c.blue()) * k));
}

/* Colores de nombre de Twitch muy oscuros (azul puro...) no se leen sobre
 * fondo oscuro: aclarar hasta que se lean */
static QColor readable(QColor c)
{
	for (int i = 0; i < 6; i++) {
		double lum = 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF();
		if (lum >= 0.42)
			break;
		c = lighten(c, 0.22);
	}
	return c;
}

static QColor argb(uint32_t v)
{
	return QColor((v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff, (v >> 24) & 0xff);
}

static QString esc(const std::string &s)
{
	return QString::fromUtf8(s.c_str()).toHtmlEscaped();
}

extern "C" TC_UI_API int tc_raster_card(int abi, const struct tc_raster_in *in, struct tc_raster_out *out)
{
	if (abi != TC_RASTER_ABI || !in || !out || !in->style)
		return 0;
	memset(out, 0, sizeof(*out));
	const tc_raster_style &st = *in->style;
	const int plat = in->platform >= 0 && in->platform < TC_PLATFORM_COUNT ? in->platform : 0;
	const std::string text = in->text ? in->text : "";
	const int font_px = st.font_px > 6 ? st.font_px : 17;

	QFont body(QString::fromUtf8(st.font_body ? st.font_body : "Inter"));
	body.setPixelSize(font_px);
	QFont label(QString::fromUtf8(st.font_label ? st.font_label : "Oswald"));
	label.setPixelSize(int(font_px * 0.72));
	label.setBold(true);
	label.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
	QFont chipf(QString::fromUtf8(st.font_body ? st.font_body : "Inter"));
	chipf.setPixelSize(int(font_px * 0.68));
	chipf.setBold(true);

	const QColor net = net_color[plat];
	QColor name_col = lighten(net, 0.3);
	if (in->color && *in->color && plat == TC_TWITCH) {
		QColor uc(QString::fromUtf8(in->color));
		if (uc.isValid())
			name_col = readable(uc);
	}

	/* Texto con los emotes como imagenes vacias del tamano de la linea: el
	 * emote de verdad (GIF animado incluido) se pinta encima en la GPU */
	const int em = int(font_px * 1.6);
	QString html = QString("<span style=\"color:%1;font-weight:600\">%2</span>&nbsp;&nbsp;")
			       .arg(name_col.name(), esc(in->user ? in->user : ""));
	if (in->flags & TC_F_MOD)
		html = "<span style=\"color:#3e8fd6\">&#x25C6;</span>&nbsp;" + html;
	else if (in->flags & TC_F_SUB)
		html = "<span style=\"color:#e9b949\">&#x2605;</span>&nbsp;" + html;
	QTextDocument doc;
	doc.setDocumentMargin(0);
	doc.setDefaultFont(body);
	QImage blank(em, em, QImage::Format_ARGB32_Premultiplied);
	blank.fill(Qt::transparent);
	size_t pos = 0;
	const int ne = in->emotes ? in->num_emotes : 0;
	for (int i = 0; i <= ne; i++) {
		size_t s = i < ne ? in->emotes[i].start : text.size();
		if (s > pos && s <= text.size())
			html += esc(text.substr(pos, s - pos));
		if (i == ne)
			break;
		QString res = QString("em%1").arg(i);
		doc.addResource(QTextDocument::ImageResource, QUrl(res), blank);
		html += QString("<img src=\"%1\" width=\"%2\" height=\"%2\" style=\"vertical-align:middle\">").arg(res).arg(em);
		pos = in->emotes[i].start + in->emotes[i].len;
	}
	if (in->amount && *in->amount)
		html += QString("&nbsp;<span style=\"color:#e9b949;font-weight:600\">%1</span>").arg(esc(in->amount));

	const bool event = in->label && *in->label;
	const QString ev_label = event ? QString::fromUtf8(in->label).toUpper() : QString();
	const QColor ev_col = argb(in->label_color ? in->label_color : 0xFF3E8FD6);

	/* chip de la red al principio de la primera linea */
	QFontMetrics cfm(chipf);
	const int chip_w = cfm.horizontalAdvance("TW") + 10, chip_h = int(font_px * 1.15);
	QTextBlockFormat bf;
	bf.setTextIndent(chip_w + 8);
	bf.setLineHeight(int(font_px * 1.5), QTextBlockFormat::FixedHeight);
	doc.setDefaultStyleSheet(QString("p { color: %1; }").arg(argb(st.text).name()));
	doc.setHtml("<p>" + html + "</p>");
	QTextCursor cur(&doc);
	cur.select(QTextCursor::Document);
	cur.mergeBlockFormat(bf);
	const int text_w = st.width - 2 * st.pad_x - (event ? 3 : 0);
	doc.setTextWidth(text_w);
	doc.setTextWidth(std::min<qreal>(text_w, doc.idealWidth() + 2));

	const int label_h = event ? int(font_px * 1.05) : 0;
	const int w = int(doc.size().width()) + 2 * st.pad_x + (event ? 3 : 0);
	const int h = int(doc.size().height()) + 2 * st.pad_y + label_h;
	QImage img(std::max(w, chip_w + 2 * st.pad_x + 20), h, QImage::Format_RGBA8888_Premultiplied);
	img.fill(Qt::transparent);
	QPainter p(&img);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::TextAntialiasing);
	QPainterPath path;
	path.addRoundedRect(QRectF(0, 0, img.width(), img.height()), st.radius, st.radius);
	p.fillPath(path, argb(st.bg));
	const int ox = st.pad_x + (event ? 3 : 0);
	if (event) {
		p.fillRect(QRectF(0, 0, 3, img.height()), ev_col);
		p.setFont(label);
		p.setPen(ev_col);
		p.drawText(QPointF(ox, st.pad_y + label.pixelSize()), ev_label);
	}
	const int oy = st.pad_y + label_h;
	QRectF chip(ox, oy + (font_px * 1.5 - chip_h) / 2.0, chip_w, chip_h);
	QPainterPath cp;
	cp.addRoundedRect(chip, 3, 3);
	p.fillPath(cp, net);
	p.setFont(chipf);
	p.setPen(QColor(0xff, 0xff, 0xff));
	p.drawText(chip, Qt::AlignCenter, net_chip[plat]);
	p.translate(ox, oy);
	doc.drawContents(&p);
	p.end();

	/* posiciones de los emotes dentro de la tarjeta */
	std::vector<tc_raster_rect> rects(ne, tc_raster_rect{0, 0, 0, 0});
	int k = 0;
	for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
		QTextLayout *lay = b.layout();
		for (auto it = b.begin(); !it.atEnd(); ++it) {
			QTextFragment fr = it.fragment();
			if (!fr.charFormat().isImageFormat())
				continue;
			for (int j = 0; j < fr.length() && k < ne; j++, k++) {
				int rel = fr.position() + j - b.position();
				QTextLine line = lay->lineForTextPosition(rel);
				if (!line.isValid())
					continue;
				qreal x = line.cursorToX(rel);
				qreal y = line.y() + (line.height() - em) / 2.0 + lay->position().y();
				rects[k] = tc_raster_rect{float(ox + x), float(oy + y), float(em), float(em)};
			}
		}
	}

	out->width = img.width();
	out->height = img.height();
	out->stride = img.width() * 4;
	out->rgba = (uint8_t *)malloc((size_t)out->stride * out->height);
	if (!out->rgba)
		return 0;
	for (int y = 0; y < out->height; y++)
		memcpy(out->rgba + (size_t)y * out->stride, img.constScanLine(y), (size_t)out->stride);
	if (ne > 0) {
		out->emotes = (tc_raster_rect *)malloc(sizeof(tc_raster_rect) * ne);
		if (out->emotes) {
			memcpy(out->emotes, rects.data(), sizeof(tc_raster_rect) * ne);
			out->num_emotes = ne;
		}
	}
	return 1;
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
