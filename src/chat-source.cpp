/* TotalChatron by DarthPoti - fuente nativa "chat en escena" (fase 0)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sin navegador por dentro. Cada mensaje se dibuja UNA vez como tarjeta
 * (Qt QPainter sobre QImage, en un hilo propio) y se sube como textura.
 * Por fotograma solo se pintan rectangulos: casi nada de CPU. Los emotes
 * animados (GIF) van encima como texturas propias de libobs que avanzan
 * con el tiempo. Fase 0: estilo Tactico con fondo Placa. */
#include <obs-module.h>
#include <graphics/image-file.h>
#include <util/platform.h>
#include <util/threading.h>
#include <util/dstr.h>

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QTextDocument>
#include <QTextBlock>
#include <QTextLayout>
#include <QTextCursor>
#include <QAbstractTextDocumentLayout>
#include <QFontDatabase>
#include <QCryptographicHash>
#include <QFile>
#include <QDir>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern "C" {
#include "chat.h"
#include "http.h"
#include "chat-source.h"
}

/* ------------------------------------------------------------ estilo */

struct tc_style {
	int width = 560;      /* ancho de la columna de mensajes */
	int height = 900;     /* alto de la fuente */
	int font_px = 17;     /* tamano base a 1080p */
	int gap = 6;          /* separacion entre mensajes */
	int max_msgs = 9;
	int pad_x = 11, pad_y = 7, radius = 6;
	QColor bg = QColor(0x11, 0x16, 0x1d, 0xE0);
	QColor text = QColor(0xe6, 0xeb, 0xf0);
	int fade_top = 48;
	float enter_s = 0.22f;
};

static const QColor net_color[TC_PLATFORM_COUNT] = {QColor(0x8b, 0x6f, 0xd6), QColor(0x53, 0xb2, 0x5d),
						     QColor(0xd6, 0x52, 0x52), QColor(0x4f, 0xc1, 0xbb)};
static const char *net_chip[TC_PLATFORM_COUNT] = {"TW", "KK", "YT", "TT"};

static QColor lighten(const QColor &c, double k)
{
	return QColor(int(c.red() + (255 - c.red()) * k), int(c.green() + (255 - c.green()) * k),
		      int(c.blue() + (255 - c.blue()) * k));
}

/* ------------------------------------------------------------ datos */

struct emote_ref {
	QRectF rect;
	std::string url;
};

struct pending_msg {
	tc_platform_t platform;
	tc_event_t kind;
	std::string id, user, user_id, color, text, amount, notice;
	uint32_t flags;
	std::vector<std::pair<size_t, size_t>> em_pos;
	std::vector<std::string> em_url;
};

struct card {
	std::string id, user_id;
	tc_platform_t platform;
	QImage img;
	gs_texture_t *tex = nullptr;
	std::vector<emote_ref> emotes;
	double born = -1; /* segundos (reloj de la fuente) cuando se mostro */
	float y = -1;     /* posicion animada */
	bool gone = false;
};

struct emote_tex {
	gs_image_file_t img = {};
	bool ready = false, tried = false;
	std::string path;
};

struct tc_chat_source {
	obs_source_t *src = nullptr;
	tc_style st;
	std::mutex mtx; /* pending, ready, deletes */
	std::condition_variable cv;
	std::deque<pending_msg> pending;
	std::deque<std::shared_ptr<card>> ready;
	std::vector<std::string> del_ids, del_users;
	bool clear_all = false;
	std::thread worker;
	std::atomic<bool> quit{false};

	/* solo hilo grafico / de video */
	std::vector<std::shared_ptr<card>> shown;
	std::map<std::string, emote_tex> emotes;
	double clock = 0;
	/* metricas para la prueba */
	std::atomic<long> rendered{0};
	std::atomic<double> raster_ms{0};
};

/* ------------------------------------------------------------ emotes en disco */

static std::string cache_dir()
{
	char *p = os_get_config_path_ptr("obs-studio/plugin_config/totalchatron/emotes");
	std::string d = p ? p : "/tmp/totalchatron-emotes";
	bfree(p);
	os_mkdirs(d.c_str());
	return d;
}

/* Descarga (una vez) y devuelve la ruta local con la extension buena */
static std::string fetch_emote(const std::string &url)
{
	if (!url.empty() && url[0] == '/')
		return url; /* archivo local (pruebas) */
	static std::mutex m;
	std::lock_guard<std::mutex> lk(m);
	QByteArray h = QCryptographicHash::hash(QByteArray::fromStdString(url), QCryptographicHash::Sha1).toHex();
	std::string base = cache_dir() + "/" + h.toStdString();
	for (const char *ext : {".gif", ".png", ".webp", ".jpg"}) {
		std::string p = base + ext;
		if (os_file_exists(p.c_str()))
			return p;
	}
	long status = 0;
	size_t len = 0;
	char *data = tc_http_ex("GET", url.c_str(), NULL, NULL, &status, &len, NULL, NULL);
	if (!data || status != 200 || len < 8) {
		bfree(data);
		return "";
	}
	const char *ext = !memcmp(data, "GIF8", 4) ? ".gif"
			  : !memcmp(data, "\x89PNG", 4) ? ".png"
			  : !memcmp(data, "RIFF", 4)   ? ".webp"
						       : ".jpg";
	std::string p = base + ext;
	FILE *f = os_fopen(p.c_str(), "wb");
	if (f) {
		fwrite(data, 1, len, f);
		fclose(f);
	}
	bfree(data);
	return p;
}

/* ------------------------------------------------------------ tarjeta */

static QString esc(const std::string &s)
{
	return QString::fromUtf8(s.c_str()).toHtmlEscaped();
}

/* Dibuja la tarjeta de un mensaje (hilo propio). Estilo Tactico + Placa. */
static std::shared_ptr<card> raster_card(const tc_style &st, const pending_msg &m)
{
	auto c = std::make_shared<card>();
	c->id = m.id;
	c->user_id = m.user_id;
	c->platform = m.platform;

	QFont body("Inter");
	body.setPixelSize(st.font_px);
	QFont label("Oswald");
	label.setPixelSize(int(st.font_px * 0.72));
	label.setBold(true);
	label.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
	QFont chipf("Inter");
	chipf.setPixelSize(int(st.font_px * 0.68));
	chipf.setBold(true);

	const QColor net = net_color[m.platform];
	QColor name_col = lighten(net, 0.3);
	if (!m.color.empty() && m.platform == TC_TWITCH) {
		QColor uc(QString::fromStdString(m.color));
		if (uc.isValid() && uc.lightness() > 90)
			name_col = uc;
	}

	/* Texto con emotes como imagenes vacias del tamano de la linea */
	const int em = int(st.font_px * 1.6);
	QString html;
	html += QString("<span style=\"color:%1;font-weight:600\">%2</span>&nbsp;&nbsp;")
			.arg(name_col.name(), esc(m.user));
	if (m.flags & 0x2)
		html = "<span style=\"color:#3e8fd6\">&#x25C6;</span>&nbsp;" + html; /* mod */
	else if (m.flags & 0x8)
		html = "<span style=\"color:#e9b949\">&#x2605;</span>&nbsp;" + html; /* sub */
	size_t pos = 0;
	QTextDocument doc;
	doc.setDocumentMargin(0);
	doc.setDefaultFont(body);
	QImage blank(em, em, QImage::Format_ARGB32_Premultiplied);
	blank.fill(Qt::transparent);
	std::vector<std::string> order;
	for (size_t i = 0; i <= m.em_pos.size(); i++) {
		size_t s = i < m.em_pos.size() ? m.em_pos[i].first : m.text.size();
		if (s > pos && s <= m.text.size())
			html += esc(m.text.substr(pos, s - pos));
		if (i == m.em_pos.size())
			break;
		QString res = QString("em%1").arg(i);
		doc.addResource(QTextDocument::ImageResource, QUrl(res), blank);
		html += QString("<img src=\"%1\" width=\"%2\" height=\"%2\" style=\"vertical-align:middle\">").arg(res).arg(em);
		order.push_back(m.em_url[i]);
		pos = m.em_pos[i].first + m.em_pos[i].second;
	}
	if (!m.amount.empty())
		html += QString("&nbsp;<span style=\"color:#e9b949;font-weight:600\">%1</span>").arg(esc(m.amount));

	const bool event = m.kind == TC_EV_NOTICE || m.kind == TC_EV_PAID;
	QString ev_label;
	QColor ev_col(0x3e, 0x8f, 0xd6);
	if (event) {
		if (m.kind == TC_EV_PAID) {
			ev_label = m.platform == TC_TIKTOK ? "REGALO" : "APOYO";
			ev_col = QColor(0xe9, 0xb9, 0x49);
		} else {
			ev_label = "AVISO";
		}
	}

	/* Chip de la red al principio de la primera linea */
	QFontMetrics cfm(chipf);
	const int chip_w = cfm.horizontalAdvance("TW") + 10, chip_h = int(st.font_px * 1.15);
	QTextBlockFormat bf;
	bf.setTextIndent(chip_w + 8);
	bf.setLineHeight(int(st.font_px * 1.5), QTextBlockFormat::FixedHeight);
	doc.setDefaultStyleSheet(QString("p { color: %1; }").arg(st.text.name()));
	doc.setHtml("<p>" + html + "</p>");
	QTextCursor cur(&doc);
	cur.select(QTextCursor::Document);
	cur.mergeBlockFormat(bf);
	const int text_w = st.width - 2 * st.pad_x - (event ? 3 : 0);
	doc.setTextWidth(text_w);
	doc.setTextWidth(std::min<qreal>(text_w, doc.idealWidth() + 2));

	const int label_h = event ? int(st.font_px * 1.05) : 0;
	const int w = int(doc.size().width()) + 2 * st.pad_x + (event ? 3 : 0);
	const int h = int(doc.size().height()) + 2 * st.pad_y + label_h;
	QImage img(std::max(w, chip_w + 2 * st.pad_x + 20), h, QImage::Format_RGBA8888_Premultiplied);
	img.fill(Qt::transparent);
	QPainter p(&img);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::TextAntialiasing);
	QPainterPath path;
	path.addRoundedRect(QRectF(0, 0, img.width(), img.height()), st.radius, st.radius);
	p.fillPath(path, st.bg);
	const int ox = st.pad_x + (event ? 3 : 0);
	if (event) {
		p.fillRect(QRectF(0, 0, 3, img.height()), ev_col);
		p.setFont(label);
		p.setPen(ev_col);
		p.drawText(QPointF(ox, st.pad_y + label.pixelSize()), ev_label);
	}
	const int oy = st.pad_y + label_h;
	/* chip */
	QRectF chip(ox, oy + (st.font_px * 1.5 - chip_h) / 2.0, chip_w, chip_h);
	QPainterPath cp;
	cp.addRoundedRect(chip, 3, 3);
	p.fillPath(cp, net);
	p.setFont(chipf);
	p.setPen(QColor(0xff, 0xff, 0xff));
	p.drawText(chip, Qt::AlignCenter, net_chip[m.platform]);
	/* texto */
	p.translate(ox, oy);
	doc.drawContents(&p);
	p.end();

	/* posiciones de los emotes dentro de la tarjeta */
	size_t k = 0;
	for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
		QTextLayout *lay = b.layout();
		for (auto it = b.begin(); !it.atEnd(); ++it) {
			QTextFragment fr = it.fragment();
			if (!fr.charFormat().isImageFormat())
				continue;
			for (int j = 0; j < fr.length() && k < order.size(); j++, k++) {
				int rel = fr.position() + j - b.position();
				QTextLine line = lay->lineForTextPosition(rel);
				if (!line.isValid())
					continue;
				qreal x = line.cursorToX(rel);
				qreal y = line.y() + (line.height() - em) / 2.0 + lay->position().y();
				c->emotes.push_back({QRectF(ox + x, oy + y, em, em), order[k]});
			}
		}
	}
	c->img = std::move(img);
	return c;
}

/* ------------------------------------------------------------ hilo de dibujo */

static void worker_loop(tc_chat_source *s)
{
	os_set_thread_name("totalchatron-raster");
	while (!s->quit) {
		pending_msg m;
		{
			std::unique_lock<std::mutex> lk(s->mtx);
			s->cv.wait_for(lk, std::chrono::milliseconds(250), [&] { return s->quit || !s->pending.empty(); });
			if (s->quit)
				break;
			if (s->pending.empty())
				continue;
			m = std::move(s->pending.front());
			s->pending.pop_front();
		}
		uint64_t t0 = os_gettime_ns();
		auto c = raster_card(s->st, m);
		s->raster_ms = s->raster_ms + (os_gettime_ns() - t0) / 1e6;
		s->rendered++;
		for (auto &e : c->emotes)
			e.url = fetch_emote(e.url); /* ya es ruta local ("" si fallo) */
		std::lock_guard<std::mutex> lk(s->mtx);
		s->ready.push_back(c);
		while (s->ready.size() > 50)
			s->ready.pop_front(); /* chat desbocado: no acumular */
	}
}

/* ------------------------------------------------------------ API para el resto */

extern "C" void tc_chat_source_push(tc_chat_source *s, const tc_msg_t *m)
{
	if (!s || !m)
		return;
	std::lock_guard<std::mutex> lk(s->mtx);
	if (m->kind == TC_EV_DELETE_MSG && m->target_id) {
		s->del_ids.push_back(m->target_id);
		return;
	}
	if (m->kind == TC_EV_DELETE_USER && m->target_id) {
		s->del_users.push_back(m->target_id);
		return;
	}
	if (m->kind == TC_EV_CLEAR) {
		s->clear_all = true;
		s->pending.clear();
		return;
	}
	if (m->kind == TC_EV_STATUS)
		return;
	pending_msg p;
	p.platform = m->platform;
	p.kind = m->kind;
	p.id = m->id ? m->id : "";
	p.user = m->user ? m->user : "";
	p.user_id = m->user_id ? m->user_id : "";
	p.color = m->color ? m->color : "";
	p.text = m->text ? m->text : "";
	if (p.text.empty() && m->status_text)
		p.text = m->status_text;
	p.amount = m->amount_text ? m->amount_text : "";
	p.flags = m->flags;
	for (size_t i = 0; i < m->num_emotes; i++) {
		p.em_pos.push_back({m->emotes[i].start, m->emotes[i].len});
		p.em_url.push_back(m->emotes[i].url ? m->emotes[i].url : "");
	}
	s->pending.push_back(std::move(p));
	while (s->pending.size() > 200)
		s->pending.pop_front();
	s->cv.notify_one();
}

extern "C" void tc_chat_source_stats(tc_chat_source *s, long *rendered, double *raster_ms)
{
	*rendered = s->rendered;
	*raster_ms = s->raster_ms;
}

/* ------------------------------------------------------------ fuente OBS */

static std::vector<tc_chat_source *> g_sources;
static std::mutex g_sources_mtx;

extern "C" void tc_chat_sources_broadcast(const tc_msg_t *m)
{
	std::lock_guard<std::mutex> lk(g_sources_mtx);
	for (auto *s : g_sources)
		tc_chat_source_push(s, m);
}

extern "C" tc_chat_source *tc_chat_source_from_obs(obs_source_t *src)
{
	return src ? (tc_chat_source *)obs_obj_get_data(src) : nullptr;
}

static const char *cs_name(void *)
{
	return "TotalChatron · Chat";
}

static void *cs_create(obs_data_t *settings, obs_source_t *src)
{
	(void)settings;
	auto *s = new tc_chat_source();
	s->src = src;
	s->worker = std::thread(worker_loop, s);
	std::lock_guard<std::mutex> lk(g_sources_mtx);
	g_sources.push_back(s);
	return s;
}

static void free_card_tex(card &c)
{
	if (c.tex) {
		gs_texture_destroy(c.tex);
		c.tex = nullptr;
	}
}

static void cs_destroy(void *data)
{
	auto *s = (tc_chat_source *)data;
	{
		std::lock_guard<std::mutex> lk(g_sources_mtx);
		g_sources.erase(std::remove(g_sources.begin(), g_sources.end(), s), g_sources.end());
	}
	s->quit = true;
	s->cv.notify_all();
	/* el hilo solo dibuja y descarga: termina en <250 ms + la descarga en curso */
	if (s->worker.joinable())
		s->worker.join();
	obs_enter_graphics();
	for (auto &c : s->shown)
		free_card_tex(*c);
	for (auto &e : s->emotes)
		gs_image_file_free(&e.second.img);
	obs_leave_graphics();
	delete s;
}

static uint32_t cs_width(void *data)
{
	return (uint32_t)((tc_chat_source *)data)->st.width;
}

static uint32_t cs_height(void *data)
{
	return (uint32_t)((tc_chat_source *)data)->st.height;
}

static void cs_tick(void *data, float seconds)
{
	auto *s = (tc_chat_source *)data;
	s->clock += seconds;
	uint64_t ns = (uint64_t)(seconds * 1e9);
	for (auto &e : s->emotes)
		if (e.second.ready && e.second.img.is_animated_gif)
			gs_image_file_tick(&e.second.img, ns);
}

static float ease_out_cubic(float t)
{
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	float u = 1 - t;
	return 1 - u * u * u;
}

static void draw_tex(gs_texture_t *tex, float x, float y, float w, float h, float alpha, bool premult)
{
	gs_effect_t *eff = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_eparam_t *img = gs_effect_get_param_by_name(eff, "image");
	gs_eparam_t *mul = gs_effect_get_param_by_name(eff, "multiplier");
	gs_effect_set_texture(img, tex);
	gs_effect_set_float(mul, alpha);
	gs_blend_state_push();
	if (premult)
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	else
		gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	gs_matrix_push();
	gs_matrix_translate3f(x, y, 0);
	while (gs_effect_loop(eff, "DrawMultiply"))
		gs_draw_sprite(tex, 0, (uint32_t)w, (uint32_t)h);
	gs_matrix_pop();
	gs_blend_state_pop();
}

static void cs_render(void *data, gs_effect_t *)
{
	auto *s = (tc_chat_source *)data;
	const tc_style &st = s->st;
	/* 1. recoger tarjetas nuevas y borrados */
	std::vector<std::shared_ptr<card>> fresh;
	std::vector<std::string> dids, dusers;
	bool clear = false;
	{
		std::lock_guard<std::mutex> lk(s->mtx);
		fresh.assign(s->ready.begin(), s->ready.end());
		s->ready.clear();
		dids.swap(s->del_ids);
		dusers.swap(s->del_users);
		clear = s->clear_all;
		s->clear_all = false;
	}
	for (auto &c : fresh) {
		const uint8_t *planes[1] = {c->img.constBits()};
		if (!c->img.isNull())
			c->tex = gs_texture_create((uint32_t)c->img.width(), (uint32_t)c->img.height(), GS_RGBA, 1, planes, 0);
		if (!c->tex)
			blog(LOG_WARNING, "[TotalChatron] no se pudo crear la textura %dx%d", c->img.width(), c->img.height());
		c->born = s->clock;
		c->img = QImage(); /* ya esta en la GPU */
		for (auto &e : c->emotes) {
			if (e.url.empty() || s->emotes.count(e.url))
				continue;
			emote_tex &et = s->emotes[e.url];
			et.path = e.url;
			gs_image_file_init(&et.img, e.url.c_str());
			gs_image_file_init_texture(&et.img);
			et.ready = et.img.texture != nullptr;
		}
		s->shown.push_back(c);
	}
	for (auto &c : s->shown) {
		if (clear)
			c->gone = true;
		for (auto &d : dids)
			if (c->id == d)
				c->gone = true;
		for (auto &u : dusers)
			if (c->user_id == u)
				c->gone = true;
	}
	/* 2. quitar lo borrado y lo que sobra */
	for (auto it = s->shown.begin(); it != s->shown.end();) {
		if ((*it)->gone) {
			free_card_tex(**it);
			it = s->shown.erase(it);
		} else {
			++it;
		}
	}
	while ((int)s->shown.size() > st.max_msgs + 2) {
		free_card_tex(*s->shown.front());
		s->shown.erase(s->shown.begin());
	}
	/* 3. colocar de abajo arriba y dibujar */
	for (auto &e : s->emotes)
		if (e.second.ready && e.second.img.is_animated_gif)
			gs_image_file_update_texture(&e.second.img);
	float bottom = (float)st.height;
	if (getenv("TOTALCHATRON_DEBUG")) {
		static uint64_t last;
		if (os_gettime_ns() - last > 1000000000ULL) {
			last = os_gettime_ns();
			blog(LOG_INFO, "[TotalChatron] debug: %zu tarjetas, reloj %.2f, primera tex %p", s->shown.size(), s->clock,
			     s->shown.empty() ? nullptr : (void *)s->shown.back()->tex);
		}
	}
	for (int i = (int)s->shown.size() - 1; i >= 0; i--) {
		card &c = *s->shown[i];
		if (!c.tex)
			continue;
		float h = (float)gs_texture_get_height(c.tex), w = (float)gs_texture_get_width(c.tex);
		float target = bottom - h;
		/* sube suave hasta su sitio */
		if (c.y < 0)
			c.y = target;
		else
			c.y += (target - c.y) * 0.25f;
		bottom = target - st.gap;
		float t = (float)((s->clock - c.born) / st.enter_s);
		float slide = (1 - ease_out_cubic(t)) * -40.f;
		float alpha = ease_out_cubic(t);
		if (c.y < st.fade_top)
			alpha *= c.y <= 0 ? 0.f : c.y / (float)st.fade_top;
		if (alpha <= 0.01f)
			continue;
		draw_tex(c.tex, slide, c.y, w, h, alpha, true);
		for (auto &e : c.emotes) {
			auto it = s->emotes.find(e.url);
			if (it == s->emotes.end() || !it->second.ready)
				continue;
			gs_image_file_t &im = it->second.img;
			float ew = (float)e.rect.width(), eh = (float)e.rect.height();
			/* respetar la proporcion del emote */
			float ar = im.cx && im.cy ? (float)im.cx / (float)im.cy : 1.f;
			float dw = ar >= 1 ? ew : eh * ar, dh = ar >= 1 ? ew / ar : eh;
			draw_tex(im.texture, slide + (float)e.rect.x() + (ew - dw) / 2, c.y + (float)e.rect.y() + (eh - dh) / 2,
				 dw, dh, alpha, false);
		}
	}
}

extern "C" void tc_chat_source_register(void)
{
	/* letras propias del plugin (OFL) */
	char *dir = obs_module_file("fonts");
	if (dir) {
		QDir d(QString::fromUtf8(dir));
		for (const QString &f : d.entryList({"*.ttf", "*.otf"}))
			QFontDatabase::addApplicationFont(d.filePath(f));
		bfree(dir);
	}
	struct obs_source_info si = {};
	si.id = "totalchatron_chat";
	si.type = OBS_SOURCE_TYPE_INPUT;
	si.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
	si.get_name = cs_name;
	si.create = cs_create;
	si.destroy = cs_destroy;
	si.get_width = cs_width;
	si.get_height = cs_height;
	si.video_tick = cs_tick;
	si.video_render = cs_render;
	si.icon_type = OBS_ICON_TYPE_TEXT;
	obs_register_source(&si);
}
