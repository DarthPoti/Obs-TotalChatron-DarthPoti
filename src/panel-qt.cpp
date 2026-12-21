/* TotalChatron by DarthPoti - panel (Qt): ventana aparte y panel acoplable
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Diseno de Patricia (multichat/diseno/v1.1). La ventana (Herramientas ›
 * CodePoti › TotalChatron) es una ventana normal que se puede maximizar; al
 * hacerla grande aparece la columna Actividad. El panel acoplable
 * (Paneles › TotalChatron) es la version compacta. Solo habla con el
 * nucleo por struct tc_core_api (ui-api.h). */
#include "ui-api.h"
#include "chat.h"
#include "raster-api.h"

#include <QAbstractListModel>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QScreen>
#include <QWindow>
#include <QMenu>
#include <QGuiApplication>
#include <QKeySequence>
#include <QWheelEvent>
#include <QSlider>
#include <QSizeGrip>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTextDocument>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace {

const tc_core_api *A = nullptr;

QString u8(const char *s)
{
	return QString::fromUtf8(s ? s : "");
}

QString T(const char *key)
{
	return u8(A->text(key));
}

void copy_to(char *dst, size_t n, const QString &s)
{
	QByteArray b = s.toUtf8();
	std::snprintf(dst, n, "%s", b.constData());
}

/* ------------------------------------------------------------ estilo comun */

const char *kNetColor[TC_PLATFORM_COUNT] = {"#8b6fd6", "#53b25d", "#d65252", "#4fc1bb", "#e07bc8"};
const char *kNetChip[TC_PLATFORM_COUNT] = {"TW", "KK", "YT", "TT", "SV"};
const char *kNetName[TC_PLATFORM_COUNT] = {"Twitch", "Kick", "YouTube", "TikTok", "Starvios"};

const char *kSheet =
	"QWidget{background:#11161d;color:#e6ebf0;font-size:13px;}"
	"QLabel{background:transparent;}"
	"QLabel#hint{color:#7d8896;}"
	"QLabel#section{color:#3e8fd6;font-weight:bold;letter-spacing:1px;}"
	"QFrame#card{background:#1a212b;border:1px solid #263041;border-radius:8px;}"
	"QTabWidget::pane{border:none;border-top:1px solid #263041;}"
	"QTabBar::tab{background:transparent;color:#b6c2cf;padding:9px 16px;border:none;font-weight:600;}"
	"QTabBar::tab:selected{color:#ffffff;border-bottom:2px solid #3e8fd6;}"
	"QLineEdit,QComboBox,QSpinBox,QPlainTextEdit{background:#1a212b;color:#e6ebf0;border:1px solid #263041;"
	"border-radius:6px;padding:5px 8px;}"
	"QComboBox QAbstractItemView{background:#1a212b;color:#e6ebf0;selection-background-color:#1f3a66;}"
	"QListView{background:#11161d;border:none;}"
	"QPushButton{background:#1a212b;color:#e6ebf0;border:1px solid #33435a;border-radius:6px;padding:6px 14px;"
	"font-weight:600;}"
	"QPushButton:hover{border-color:#3e8fd6;}"
	"QPushButton:checked{background:#1f3a66;border-color:#3e8fd6;}"
	"QPushButton#primary{background:#3e8fd6;border-color:#3e8fd6;color:#ffffff;}"
	"QPushButton#danger{color:#cf4655;border-color:#cf4655;}"
	"QPushButton#link{background:transparent;border:none;color:#b6c2cf;font-weight:normal;padding:2px 6px;}"
	"QPushButton#link:hover{color:#ffffff;}"
	"QPushButton#chip{padding:3px 8px;border-radius:5px;font-size:12px;}"
	"QCheckBox{background:transparent;spacing:8px;}"
	"QSlider::groove:horizontal{height:4px;background:#263041;border-radius:2px;}"
	"QSlider::handle:horizontal{width:14px;margin:-6px 0;border-radius:7px;background:#3e8fd6;}"
	"QScrollBar:vertical{background:#11161d;width:10px;}"
	"QScrollBar::handle:vertical{background:#263041;border-radius:5px;min-height:30px;}"
	"QScrollBar::add-line,QScrollBar::sub-line{height:0;}";

QString chip_html(int p, int px = 14)
{
	return QString("<span style=\"background:%1;color:#fff;font-weight:bold;font-size:%3px;\">&nbsp;%2&nbsp;</span>")
		.arg(kNetColor[p], kNetChip[p])
		.arg(std::max(9, px * 10 / 14));
}

QString status_color(int st, bool enabled)
{
	if (!enabled || st == TC_ST_STOPPED)
		return "#7d8896";
	switch (st) {
	case TC_ST_CONNECTED:
		return "#53b25d";
	case TC_ST_WAITING_LIVE:
	case TC_ST_CONNECTING:
		return "#e9b949";
	default:
		return "#cf4655";
	}
}

/* ------------------------------------------------------------ almacen de mensajes */

/* Listas que pintan mensajes: cada una guarda su propio maquetado (ancho y
 * tamano de letra distintos) */
enum { SLOT_CHAT, SLOT_EVENTS, SLOT_DOCK, SLOT_LIVE, SLOT_PROMPT, SLOT_FLOAT, NUM_SLOTS };

struct Msg {
	tc_ui_msg m;
	std::shared_ptr<QTextDocument> doc[NUM_SLOTS]; /* maquetado para doc_w y doc_px */
	int doc_w[NUM_SLOTS] = {-1, -1, -1, -1, -1, -1};
	int doc_px[NUM_SLOTS] = {0, 0, 0, 0, 0, 0};
	/* tarjeta con el diseno de la escena (boton «Diseno de escena») */
	QImage card[NUM_SLOTS];
	/* emotes animados de la tarjeta: se pintan encima, fotograma a fotograma */
	std::vector<std::pair<QRectF, std::string>> card_anim[NUM_SLOTS];
	int card_key[NUM_SLOTS] = {0, 0, 0, 0, 0, 0}; /* ancho + letra + estilo con que se dibujo */
	void dirty()
	{
		for (int i = 0; i < NUM_SLOTS; i++) {
			doc_w[i] = -1;
			card_key[i] = 0;
		}
	}
};

/* Tamano de letra de las listas (Ajustes del panel; A- / A+ o Ctrl + rueda) */
int g_panel_px = 14, g_live_px = 24;
/* Chat flotante: letra y opacidad del fondo de los mensajes (0-100) */
int g_float_px = 16, g_float_alpha = 55;
/* «Diseno de escena»: el chat de la ventana (Chat, En directo y pantalla
 * completa) se dibuja con el estilo y el fondo elegidos para la escena */
bool g_scene_look = false;
QByteArray g_scene_style = "tactico", g_scene_bg = "placa";
int g_look_gen = 1; /* sube cada vez que cambia el diseno */

/* Un solo almacen para la ventana y el panel acoplable. Pide al nucleo los
 * mensajes nuevos cada 150 ms. Nunca se destruye (vive lo que OBS). */
/* Avisos del almacen: cada uno va atado a su widget y se olvida solo cuando
 * el widget desaparece (al cerrar OBS el panel acoplable se destruye antes). */
template<typename... Args> class Listeners {
	std::vector<std::pair<QPointer<QObject>, std::function<void(Args...)>>> v;

public:
	void add(QObject *owner, std::function<void(Args...)> f) { v.emplace_back(owner, std::move(f)); }
	void operator()(Args... a)
	{
		/* copia: un aviso puede crear o borrar widgets */
		auto copy = v;
		for (auto &p : copy)
			if (p.first)
				p.second(a...);
		v.erase(std::remove_if(v.begin(), v.end(), [](auto &p) { return p.first.isNull(); }), v.end());
	}
};

class Store;
class Store : public QObject {
	Q_DISABLE_COPY(Store)
public:
	static Store *get()
	{
		static Store *s = new Store();
		return s;
	}
	/* al salir de OBS: no volver a pedir nada al nucleo (se va a descargar) */
	static bool stopped;
	void stop()
	{
		stopped = true;
		timer.stop();
		anim_timer.stop();
	}
	std::deque<std::shared_ptr<Msg>> msgs;
	uint64_t last_seq = 0;
	std::vector<tc_ui_status> status;
	std::map<std::string, QImage> emotes; /* url -> imagen (vacia = cargando o fallo) */
	/* GIF animados (7TV, BTTV, FFZ, Twitch...): todos los fotogramas */
	struct Anim {
		std::vector<QPixmap> frames;
		std::vector<int> ends; /* ms en que acaba cada fotograma */
		int total = 0;
	};
	std::map<std::string, Anim> anims;
	QElapsedTimer clock;
	Listeners<> on_anim; /* toca pasar de fotograma (20 por segundo) */
	/* fotograma de ahora de un emote animado (nullptr si no es animado) */
	const QPixmap *frame(const std::string &url) const
	{
		auto it = anims.find(url);
		if (it == anims.end() || it->second.frames.empty() || it->second.total <= 0)
			return nullptr;
		const Anim &a = it->second;
		const int t = int(clock.elapsed() % a.total);
		size_t i = std::upper_bound(a.ends.begin(), a.ends.end(), t) - a.ends.begin();
		return &a.frames[std::min(i, a.frames.size() - 1)];
	}
	bool animated(const tc_ui_msg &m) const
	{
		if (anims.empty())
			return false;
		for (int i = 0; i < m.num_emotes; i++)
			if (anims.count(m.emotes[i].url))
				return true;
		return false;
	}
	std::set<std::string> loading;
	/* actividad: marcas de tiempo por red y quien escribe mas */
	std::deque<std::pair<int64_t, int>> recent;
	std::map<QString, int> chatters;
	Listeners<int> on_new;
	Listeners<> on_status;
	Listeners<> on_emote;
	Listeners<> on_font;
	Listeners<> on_look; /* cambio de «Diseno de escena» o de estilo */

	void emote_wanted(const std::string &url)
	{
		if (url.empty() || emotes.count(url) || loading.count(url))
			return;
		loading.insert(url);
		std::string u = url;
		QThreadPool::globalInstance()->start([this, u]() {
			char path[1024] = {0};
			QImage img;
			std::vector<QImage> frames;
			std::vector<int> delays;
			if (A->emote_path(u.c_str(), path, sizeof(path))) {
				QImageReader rd(QString::fromUtf8(path));
				rd.setDecideFormatFromContent(true);
				if (rd.supportsAnimation()) {
					/* GIF animado: todos los fotogramas (maximo 200) */
					while (frames.size() < 200) {
						QImage f = rd.read();
						if (f.isNull())
							break;
						int d = rd.nextImageDelay();
						frames.push_back(f.convertToFormat(QImage::Format_ARGB32_Premultiplied));
						delays.push_back(d >= 20 ? d : 100);
						if (!rd.canRead())
							break;
					}
					if (!frames.empty())
						img = frames[0];
				}
				if (img.isNull())
					img.load(QString::fromUtf8(path));
			}
			QMetaObject::invokeMethod(
				this,
				[this, u, img, frames, delays]() {
					loading.erase(u);
					emotes[u] = img;
					if (frames.size() > 1) {
						Anim a;
						for (size_t i = 0; i < frames.size(); i++) {
							a.frames.push_back(QPixmap::fromImage(frames[i]));
							a.total += delays[i];
							a.ends.push_back(a.total);
						}
						anims[u] = std::move(a);
						if (!anim_timer.isActive())
							anim_timer.start(50);
					}
					on_emote();
				},
				Qt::QueuedConnection);
		});
	}

private:
	QTimer timer, anim_timer;
	int status_tick = 0;
	Store()
	{
		tc_config c;
		A->get_config(&c);
		g_panel_px = c.panel_px;
		g_live_px = c.live_px;
		g_float_px = c.float_px;
		g_float_alpha = c.float_alpha;
		g_scene_look = c.panel_scene;
		g_scene_style = QByteArray(c.style);
		g_scene_bg = QByteArray(c.background);
		clock.start();
		connect(&anim_timer, &QTimer::timeout, this, [this]() {
			if (!stopped)
				on_anim();
		});
		connect(&timer, &QTimer::timeout, this, [this]() { poll(); });
		timer.start(150);
		poll();
	}
	void poll()
	{
		if (stopped)
			return;
		static tc_ui_msg buf[64];
		int added = 0;
		for (;;) {
			int n = A->messages_since(last_seq, buf, 64);
			for (int i = 0; i < n; i++) {
				auto m = std::make_shared<Msg>();
				m->m = buf[i];
				last_seq = buf[i].seq;
				if (!(buf[i].flags & (TC_F_TEST | TC_F_HIGHLIGHT))) {
					recent.push_back({buf[i].time_ms, buf[i].platform});
					if (buf[i].kind == TC_EV_CHAT)
						chatters[QString("%1|%2").arg(buf[i].platform).arg(u8(buf[i].user))]++;
				}
				msgs.push_back(m);
			}
			added += n;
			if (n < 64)
				break;
		}
		while (msgs.size() > 2000)
			msgs.pop_front();
		int64_t cut = QDateTime::currentMSecsSinceEpoch() - 60000;
		while (!recent.empty() && recent.front().first < cut)
			recent.pop_front();
		if (added)
			on_new(added);
		if (++status_tick >= 4 || status.empty()) {
			status_tick = 0;
			tc_ui_status st[TC_MAX_CHANNELS];
			int n = A->status(st, TC_MAX_CHANNELS);
			status.assign(st, st + n);
			on_status();
		}
	}
};

/* ------------------------------------------------------------ lista de mensajes */

class ChatModel : public QAbstractListModel {
public:
	int filter = -1;         /* -1 todas, 0-3 una red */
	int mask = (1 << TC_PLATFORM_COUNT) - 1; /* redes que se ven (bit = plataforma) */
	bool only_events = false;
	QString search;
	std::vector<std::shared_ptr<Msg>> rows;

	bool accepts(const Msg &m) const
	{
		if (filter >= 0 && m.m.platform != filter)
			return false;
		if (!(mask & (1 << m.m.platform)))
			return false;
		if (only_events && m.m.kind == TC_EV_CHAT && !(m.m.flags & TC_F_HIGHLIGHT))
			return false;
		if (!search.isEmpty() && !u8(m.m.text).contains(search, Qt::CaseInsensitive) &&
		    !u8(m.m.user).contains(search, Qt::CaseInsensitive))
			return false;
		return true;
	}
	void rebuild()
	{
		beginResetModel();
		rows.clear();
		for (auto &m : Store::get()->msgs)
			if (accepts(*m))
				rows.push_back(m);
		endResetModel();
	}
	void append(int added)
	{
		auto &all = Store::get()->msgs;
		std::vector<std::shared_ptr<Msg>> add;
		for (size_t i = all.size() >= (size_t)added ? all.size() - added : 0; i < all.size(); i++)
			if (accepts(*all[i]))
				add.push_back(all[i]);
		/* lo que el almacen ya ha soltado */
		size_t drop = 0;
		if (!all.empty())
			while (drop < rows.size() && rows[drop]->m.seq < all.front()->m.seq)
				drop++;
		if (drop) {
			beginRemoveRows(QModelIndex(), 0, (int)drop - 1);
			rows.erase(rows.begin(), rows.begin() + drop);
			endRemoveRows();
		}
		if (!add.empty()) {
			beginInsertRows(QModelIndex(), (int)rows.size(), (int)(rows.size() + add.size() - 1));
			rows.insert(rows.end(), add.begin(), add.end());
			endInsertRows();
		}
	}
	void relayout()
	{
		for (auto &r : rows)
			r->dirty();
		if (!rows.empty())
			emit dataChanged(index(0), index((int)rows.size() - 1));
	}
	int rowCount(const QModelIndex &parent = QModelIndex()) const override
	{
		return parent.isValid() ? 0 : (int)rows.size();
	}
	QVariant data(const QModelIndex &, int) const override { return QVariant(); }
	Msg *at(const QModelIndex &i) const
	{
		return i.isValid() && i.row() < (int)rows.size() ? rows[i.row()].get() : nullptr;
	}
};

QString esc(const QString &s)
{
	return s.toHtmlEscaped();
}

/* HTML de un mensaje para la lista (hora, chip, insignias, nombre, texto) */
QString msg_html(const tc_ui_msg &m, int px)
{
	QString name_col = kNetColor[m.platform];
	if (m.platform == TC_TWITCH && m.color[0]) {
		QColor c(u8(m.color));
		for (int i = 0; c.isValid() && i < 6; i++) {
			double lum = 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF();
			if (lum >= 0.42)
				break;
			c = QColor(int(c.red() + (255 - c.red()) * 0.22), int(c.green() + (255 - c.green()) * 0.22),
				   int(c.blue() + (255 - c.blue()) * 0.22));
		}
		if (c.isValid())
			name_col = c.name();
	}
	QString h;
	bool event = m.kind == TC_EV_NOTICE || m.kind == TC_EV_PAID || (m.flags & TC_F_HIGHLIGHT);
	if (event) {
		QString lab = m.flags & TC_F_HIGHLIGHT ? T("Etiqueta.Destacado")
			      : m.kind == TC_EV_PAID ? T(m.platform == TC_TIKTOK ? "Etiqueta.Regalo" : "Etiqueta.Apoyo")
						     : T("Etiqueta.Aviso");
		QString col = m.kind == TC_EV_PAID || (m.flags & TC_F_HIGHLIGHT) ? "#e9b949" : "#3e8fd6";
		h += QString("<span style=\"color:%1;font-size:%4px;font-weight:bold;\">%2%3</span><br>")
			     .arg(col, esc(lab.toUpper()), m.amount[0] ? " · " + esc(u8(m.amount)) : QString())
			     .arg(std::max(9, px * 10 / 14));
	}
	QString time = QDateTime::fromMSecsSinceEpoch(m.time_ms).toString("HH:mm");
	h += QString("<span style=\"color:#7d8896;\">%1</span>&nbsp;%2&nbsp;").arg(time, chip_html(m.platform, px));
	if (m.flags & TC_F_OWNER)
		h += "<span style=\"color:#cf4655;\">&#x265B;</span>&nbsp;";
	else if (m.flags & TC_F_MOD)
		h += "<span style=\"color:#3e8fd6;\">&#x25C6;</span>&nbsp;";
	else if (m.flags & TC_F_VIP)
		h += "<span style=\"color:#d65bb5;\">&#x25C7;</span>&nbsp;";
	if (m.flags & TC_F_SUB)
		h += "<span style=\"color:#e9b949;\">&#x2605;</span>&nbsp;";
	h += QString("<span style=\"color:%1;font-weight:600;\">%2</span>&nbsp;&nbsp;").arg(name_col, esc(u8(m.user)));
	QByteArray text(m.text);
	int pos = 0;
	auto *st = Store::get();
	const int em = px * 11 / 7; /* emotes a escala de la letra (22 px con 14) */
	for (int i = 0; i <= m.num_emotes; i++) {
		int s = i < m.num_emotes ? m.emotes[i].start : text.size();
		if (s > pos && s <= text.size())
			h += esc(QString::fromUtf8(text.mid(pos, s - pos)));
		if (i == m.num_emotes)
			break;
		std::string url = m.emotes[i].url;
		auto it = st->emotes.find(url);
		if (it != st->emotes.end() && !it->second.isNull()) {
			h += QString("<img src=\"em:%1\" height=\"%2\" style=\"vertical-align:middle\">")
				     .arg(QString::fromStdString(url).toHtmlEscaped())
				     .arg(em);
		} else {
			st->emote_wanted(url);
			h += esc(QString::fromUtf8(text.mid(m.emotes[i].start, m.emotes[i].len)));
		}
		pos = m.emotes[i].start + m.emotes[i].len;
	}
	if (!event && m.amount[0])
		h += QString("&nbsp;<span style=\"color:#e9b949;font-weight:600;\">%1</span>").arg(esc(u8(m.amount)));
	return h;
}

class ChatDelegate : public QStyledItemDelegate {
public:
	ChatModel *model;
	bool compact;
	int slot;
	int px = 14;
	ChatDelegate(ChatModel *m, bool c, int sl, QObject *parent)
		: QStyledItemDelegate(parent), model(m), compact(c), slot(sl)
	{
	}

	QTextDocument *doc_for(Msg *m, int w) const
	{
		if (m->doc[slot] && m->doc_w[slot] == w && m->doc_px[slot] == px)
			return m->doc[slot].get();
		auto d = std::make_shared<QTextDocument>();
		QFont f = QApplication::font();
		f.setPixelSize(px);
		d->setDefaultFont(f);
		d->setDocumentMargin(0);
		d->setDefaultStyleSheet("body{color:#e6ebf0;}");
		auto *st = Store::get();
		for (int i = 0; i < m->m.num_emotes; i++) {
			auto it = st->emotes.find(m->m.emotes[i].url);
			if (it != st->emotes.end() && !it->second.isNull())
				d->addResource(QTextDocument::ImageResource,
					       QUrl("em:" + QString::fromStdString(m->m.emotes[i].url)), it->second);
		}
		d->setHtml("<body>" + msg_html(m->m, px) + "</body>");
		d->setTextWidth(w);
		m->doc[slot] = d;
		m->doc_w[slot] = w;
		m->doc_px[slot] = px;
		return d.get();
	}
	int text_w(const QStyleOptionViewItem &opt) const { return std::max(80, opt.rect.width() - 24); }
	bool scene() const
	{
		return g_scene_look && (slot == SLOT_CHAT || slot == SLOT_LIVE || slot == SLOT_PROMPT || slot == SLOT_FLOAT ||
					slot == SLOT_DOCK);
	}
	int card_gap() const { return std::max(4, px * 6 / 17); }
	/* Tarjeta del mensaje dibujada igual que en la fuente de la escena */
	const QImage &card_for(Msg *m, int w) const
	{
		const int key = (w * 131 + px) * 977 + g_look_gen;
		if (m->card_key[slot] == key)
			return m->card[slot];
		const tc_ui_msg &u = m->m;
		tc_raster_style rs = {};
		rs.id = g_scene_style.constData();
		rs.background = g_scene_bg.constData();
		rs.width = w;
		rs.font_px = px;
		rs.pad_x = std::max(4, 11 * px / 17);
		rs.pad_y = std::max(3, 7 * px / 17);
		rs.radius = 6;
		rs.bg = 0xE011161D;
		rs.text = 0xFFE6EBF0;
		rs.font_body = "Inter";
		rs.font_label = "Oswald";
		QByteArray lab;
		uint32_t lab_col = 0xFF3E8FD6;
		if (u.flags & TC_F_HIGHLIGHT) {
			lab = T("Etiqueta.Destacado").toUtf8();
			lab_col = 0xFFE9B949;
		} else if (u.kind == TC_EV_PAID) {
			lab = T(u.platform == TC_TIKTOK ? "Etiqueta.Regalo" : "Etiqueta.Apoyo").toUtf8();
			lab_col = 0xFFE9B949;
		} else if (u.kind == TC_EV_NOTICE) {
			lab = T("Etiqueta.Aviso").toUtf8();
		}
		QByteArray hhmm = QDateTime::fromMSecsSinceEpoch(u.time_ms).toString("HH:mm").toUtf8();
		tc_raster_emote_in em[TC_UI_MAX_EMOTES];
		const int ne = std::min(u.num_emotes, (int)TC_UI_MAX_EMOTES);
		for (int i = 0; i < ne; i++) {
			em[i].start = (size_t)u.emotes[i].start;
			em[i].len = (size_t)u.emotes[i].len;
		}
		tc_raster_in in = {};
		in.platform = u.platform;
		in.kind = u.kind;
		in.flags = u.flags;
		in.user = u.user;
		in.color = u.color[0] ? u.color : nullptr;
		in.text = u.text;
		in.amount = u.amount[0] ? u.amount : nullptr;
		in.time = hhmm.constData();
		in.label = lab.isEmpty() ? nullptr : lab.constData();
		in.label_color = lab_col;
		in.emotes = ne ? em : nullptr;
		in.num_emotes = ne;
		in.style = &rs;
		tc_raster_out out = {};
		QImage img;
		if (tc_raster_card(TC_RASTER_ABI, &in, &out) && out.rgba && out.width > 0 && out.height > 0) {
			img = QImage(out.rgba, out.width, out.height, out.stride, QImage::Format_RGBA8888_Premultiplied).copy();
			/* emotes encima, en el hueco que deja la tarjeta */
			auto *st = Store::get();
			QPainter p(&img);
			p.setRenderHint(QPainter::SmoothPixmapTransform);
			m->card_anim[slot].clear();
			for (int i = 0; i < ne && i < out.num_emotes; i++) {
				const QRectF er(out.emotes[i].x, out.emotes[i].y, out.emotes[i].w, out.emotes[i].h);
				if (st->anims.count(u.emotes[i].url)) {
					m->card_anim[slot].push_back({er, u.emotes[i].url});
					continue;
				}
				auto it = st->emotes.find(u.emotes[i].url);
				if (it != st->emotes.end() && !it->second.isNull())
					p.drawImage(er, it->second);
				else
					st->emote_wanted(u.emotes[i].url);
			}
		}
		tc_raster_free(&out);
		m->card[slot] = img;
		m->card_key[slot] = key;
		return m->card[slot];
	}
	QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &idx) const override
	{
		Msg *m = model->at(idx);
		if (!m)
			return QSize(0, 0);
		if (scene()) {
			const QImage &c = card_for(m, text_w(opt));
			if (!c.isNull())
				return QSize(opt.rect.width(), c.height() + card_gap());
		}
		QTextDocument *d = doc_for(m, text_w(opt));
		const int pad = compact ? 8 : std::max(12, px * 12 / 14);
		return QSize(opt.rect.width(), int(d->size().height()) + pad);
	}
	void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override
	{
		Msg *m = model->at(idx);
		if (!m)
			return;
		p->save();
		QRect r = opt.rect;
		bool sel = opt.state & QStyle::State_Selected;
		if (scene()) {
			const QImage &c = card_for(m, text_w(opt));
			if (!c.isNull()) {
				if (slot != SLOT_FLOAT) /* flotante: solo las tarjetas, sobre el juego */
					p->fillRect(r, QColor("#11161d"));
				if (sel)
					p->fillRect(r, QColor(31, 58, 102, 150));
				if (m->m.hidden || m->m.filtered)
					p->setOpacity(0.38);
				const QPoint at(r.left() + 12, r.top() + card_gap() / 2);
				p->drawImage(at, c);
				if (!m->card_anim[slot].empty()) {
					p->setRenderHint(QPainter::SmoothPixmapTransform);
					auto *st = Store::get();
					for (auto &a : m->card_anim[slot])
						if (const QPixmap *f = st->frame(a.second))
							p->drawPixmap(a.first.translated(at), *f, QRectF(f->rect()));
				}
				p->restore();
				return;
			}
		}
		bool event = m->m.kind != TC_EV_CHAT || (m->m.flags & TC_F_HIGHLIGHT);
		QColor bg = sel ? QColor("#1f3a66") : event ? QColor("#18202b") : QColor("#11161d");
		if (slot == SLOT_FLOAT)
			bg.setAlpha(std::clamp(g_float_alpha * 255 / 100, 0, 255));
		p->fillRect(r, bg);
		if (event)
			p->fillRect(QRect(r.left(), r.top(), 3, r.height()),
				    QColor(m->m.kind == TC_EV_PAID || (m->m.flags & TC_F_HIGHLIGHT) ? "#e9b949" : "#3e8fd6"));
		p->setPen(slot == SLOT_FLOAT ? QColor(255, 255, 255, 18) : QColor("#1d2530"));
		p->drawLine(r.bottomLeft(), r.bottomRight());
		QTextDocument *d = doc_for(m, text_w(opt));
		/* emotes animados: el documento pide la imagen al pintar; se le da
		 * el fotograma de ahora (mismo tamano, no hay que maquetar otra vez) */
		if (Store::get()->animated(m->m)) {
			auto *st = Store::get();
			for (int i = 0; i < m->m.num_emotes; i++)
				if (const QPixmap *f = st->frame(m->m.emotes[i].url))
					d->addResource(QTextDocument::ImageResource,
						       QUrl("em:" + QString::fromStdString(m->m.emotes[i].url)), *f);
		}
		p->translate(r.left() + 12, r.top() + (compact ? 4 : std::max(6, px * 6 / 14)));
		if (m->m.hidden || m->m.filtered)
			p->setOpacity(0.38);
		d->drawContents(p);
		p->restore();
	}
};

class ChatList : public QListView {
public:
	ChatModel model;
	ChatDelegate *delegate;
	bool follow = true;
	std::function<void()> on_follow_changed;
	int slot;
	ChatList(int sl, bool compact, QWidget *parent) : QListView(parent), slot(sl)
	{
		delegate = new ChatDelegate(&model, compact, sl, this);
		delegate->px = font_px();
		Store::get()->on_font.add(this, [this]() { set_px(font_px()); });
		Store::get()->on_look.add(this, [this]() {
			model.relayout();
			doItemsLayout();
			if (follow)
				scrollToBottom();
		});
		setModel(&model);
		setItemDelegate(delegate);
		setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
		setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		setUniformItemSizes(false);
		setSelectionMode(QAbstractItemView::SingleSelection);
		setFrameShape(QFrame::NoFrame);
		connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int v) {
			bool f = v >= verticalScrollBar()->maximum() - 4;
			if (f != follow) {
				follow = f;
				if (on_follow_changed)
					on_follow_changed();
			}
		});
		auto *st = Store::get();
		model.rebuild();
		st->on_new.add(this, [this](int added) {
			QPointer<ChatList> self(this);
			bool f = follow;
			model.append(added);
			if (self && f)
				scrollToBottom();
		});
		st->on_emote.add(this, [this]() {
			model.relayout();
			doItemsLayout();
		});
		st->on_anim.add(this, [this]() { repaint_animated(); });
		QTimer::singleShot(0, this, [this]() { scrollToBottom(); });
	}
	int font_px() const
	{
		return slot == SLOT_FLOAT	    ? g_float_px
		       : slot == SLOT_LIVE || slot == SLOT_PROMPT ? g_live_px
		       : slot == SLOT_DOCK			  ? std::max(10, g_panel_px - 1)
								  : g_panel_px;
	}
	void set_px(int px)
	{
		if (px == delegate->px)
			return;
		delegate->px = px;
		model.relayout();
		doItemsLayout();
		if (follow)
			scrollToBottom();
	}
	void refilter()
	{
		model.rebuild();
		scrollToBottom();
		follow = true;
	}
	Msg *selected() const
	{
		auto idx = selectionModel()->currentIndex();
		return model.at(idx);
	}

	/* Ctrl + rueda: letra mas grande o mas pequena */
	std::function<void(int delta)> on_zoom;

	/* solo las filas a la vista con emotes animados */
	void repaint_animated()
	{
		if (!isVisible() || model.rows.empty())
			return;
		auto *st = Store::get();
		const QRect vr = viewport()->rect();
		QModelIndex i = indexAt(vr.topLeft());
		if (!i.isValid())
			i = model.index(0);
		QRegion dirty;
		for (int row = i.row(); row < (int)model.rows.size(); row++) {
			const QRect rr = visualRect(model.index(row));
			if (rr.top() > vr.bottom())
				break;
			if (st->animated(model.rows[row]->m))
				dirty += rr;
		}
		if (!dirty.isEmpty())
			viewport()->update(dirty);
	}

protected:
	void wheelEvent(QWheelEvent *e) override
	{
		if ((e->modifiers() & Qt::ControlModifier) && on_zoom) {
			int d = e->angleDelta().y();
			if (d)
				on_zoom(d > 0 ? 1 : -1);
			e->accept();
			return;
		}
		QListView::wheelEvent(e);
	}
	void resizeEvent(QResizeEvent *e) override
	{
		QListView::resizeEvent(e);
		model.relayout();
		if (follow)
			scrollToBottom();
	}
};

bool Store::stopped = false;

/* A- / A+ / Ctrl + rueda: cambia la letra de las listas y la guarda */
void change_font(bool live, int delta)
{
	int &px = live ? g_live_px : g_panel_px;
	int nx = std::clamp(px + delta * (live ? 2 : 1), live ? 12 : 10, live ? 72 : 40);
	if (nx == px)
		return;
	px = nx;
	tc_config c;
	A->get_config(&c);
	c.panel_px = g_panel_px;
	c.live_px = g_live_px;
	A->set_config(&c);
	Store::get()->on_font();
}

/* Botones A- y A+ para una lista */
QWidget *font_buttons(bool live)
{
	auto *w = new QWidget();
	auto *h = new QHBoxLayout(w);
	h->setContentsMargins(0, 0, 0, 0);
	h->setSpacing(4);
	auto *minus = new QPushButton("A−");
	auto *plus = new QPushButton("A+");
	for (auto *b : {minus, plus}) {
		b->setObjectName("chip");
		b->setFixedWidth(38);
		b->setToolTip(T("Panel.LetraAyuda"));
	}
	h->addWidget(minus);
	h->addWidget(plus);
	QObject::connect(minus, &QPushButton::clicked, w, [live]() { change_font(live, -1); });
	QObject::connect(plus, &QPushButton::clicked, w, [live]() { change_font(live, +1); });
	return w;
}

/* Lee del nucleo el estilo de la escena y el boton «Diseno de escena»; si algo
 * cambia, las listas se vuelven a dibujar */
void sync_look()
{
	tc_config c;
	A->get_config(&c);
	QByteArray st(c.style), bg(c.background);
	if (c.panel_scene == g_scene_look && st == g_scene_style && bg == g_scene_bg)
		return;
	g_scene_look = c.panel_scene;
	g_scene_style = st;
	g_scene_bg = bg;
	g_look_gen++;
	Store::get()->on_look();
}

/* Boton «Diseno de escena» (Chat, En directo y pantalla completa: todos a la vez) */
QPushButton *scene_button()
{
	auto *b = new QPushButton(T("Panel.DisenoEscena"));
	b->setObjectName("chip");
	b->setCheckable(true);
	b->setChecked(g_scene_look);
	b->setCursor(Qt::PointingHandCursor);
	b->setToolTip(T("Panel.DisenoEscenaAyuda"));
	b->setStyleSheet("QPushButton:checked{background:#3e8fd6;color:#fff;border-color:#3e8fd6;}");
	QObject::connect(b, &QPushButton::toggled, b, [](bool on) {
		tc_config c;
		A->get_config(&c);
		if (c.panel_scene == on)
			return;
		c.panel_scene = on;
		A->set_config(&c);
		sync_look();
	});
	QPointer<QPushButton> pb(b);
	Store::get()->on_look.add(b, [pb]() {
		if (pb && pb->isChecked() != g_scene_look) {
			QSignalBlocker blk(pb);
			pb->setChecked(g_scene_look);
		}
	});
	return b;
}

/* ------------------------------------------------------------ piezas comunes */

QLabel *section(const QString &t)
{
	auto *l = new QLabel(t.toUpper());
	l->setObjectName("section");
	return l;
}

QFrame *card()
{
	auto *f = new QFrame();
	f->setObjectName("card");
	return f;
}

/* Botones de filtro por red con contador: Todas TW KK YT TT SV Eventos */
class FilterBar : public QWidget {
public:
	QPushButton *btn[TC_PLATFORM_COUNT + 2];
	std::function<void(int filter, bool events)> changed;
	bool counters;
	FilterBar(bool with_counters, QWidget *parent = nullptr) : QWidget(parent), counters(with_counters)
	{
		auto *h = new QHBoxLayout(this);
		h->setContentsMargins(0, 0, 0, 0);
		h->setSpacing(6);
		auto *g = new QButtonGroup(this);
		for (int i = 0; i < TC_PLATFORM_COUNT + 2; i++) {
			btn[i] = new QPushButton();
			btn[i]->setObjectName("chip");
			btn[i]->setCheckable(true);
			btn[i]->setCursor(Qt::PointingHandCursor);
			g->addButton(btn[i], i);
			h->addWidget(btn[i]);
			if (i >= 1 && i <= TC_PLATFORM_COUNT)
				btn[i]->setStyleSheet(QString("QPushButton{color:%1;}QPushButton:checked{background:%1;color:#fff;"
							      "border-color:%1;}")
							      .arg(kNetColor[i - 1]));
		}
		h->addStretch(1);
		btn[0]->setChecked(true);
		connect(g, &QButtonGroup::idClicked, this, [this](int id) {
			if (changed)
				changed(id >= 1 && id <= TC_PLATFORM_COUNT ? id - 1 : -1, id == TC_PLATFORM_COUNT + 1);
		});
		update_counts();
	}
	void update_counts()
	{
		int c[TC_PLATFORM_COUNT] = {0};
		if (counters)
			A->counts(c);
		btn[0]->setText(T("Panel.Todas"));
		for (int i = 0; i < TC_PLATFORM_COUNT; i++)
			btn[i + 1]->setText(counters ? QString("%1 %2").arg(kNetChip[i]).arg(c[i]) : kNetChip[i]);
		btn[TC_PLATFORM_COUNT + 1]->setText(T("Panel.SoloEventos"));
	}
};

/* ------------------------------------------------------------ lectura a pantalla completa */

/* Para un monitor aparte o un prompter: solo el chat, las redes que se
 * quieren ver y A- / A+. Esc (o la x pequena) la cierra. */
class PrompterWindow : public QWidget {
public:
	ChatList *list;
	QPushButton *net[TC_PLATFORM_COUNT];
	QLabel *total;
	/* ventana suelta (sin padre): no se minimiza ni se cierra con el panel */
	PrompterWindow() : QWidget(nullptr, Qt::Window)
	{
		setAttribute(Qt::WA_DeleteOnClose, false);
		setWindowTitle("TotalChatron · " + T("Pestana.Directo"));
		setStyleSheet(kSheet);
		auto *v = new QVBoxLayout(this);
		v->setContentsMargins(10, 6, 10, 6);
		v->setSpacing(4);
		auto *top = new QHBoxLayout();
		top->setSpacing(6);
		tc_config c;
		A->get_config(&c);
		total = new QLabel();
		total->setToolTip(T("Panel.EspectadoresAyuda"));
		total->setStyleSheet("color:#e6ebf0;font-weight:700;padding:0 8px 0 2px;");
		top->addWidget(total);
		for (int i = 0; i < TC_PLATFORM_COUNT; i++) {
			net[i] = new QPushButton(kNetChip[i]);
			net[i]->setObjectName("chip");
			net[i]->setCheckable(true);
			net[i]->setChecked(c.prompt_mask & (1 << i));
			net[i]->setCursor(Qt::PointingHandCursor);
			net[i]->setToolTip(T("Panel.LecturaRedAyuda"));
			net[i]->setStyleSheet(QString("QPushButton{color:%1;}QPushButton:checked{background:%1;color:#fff;"
						      "border-color:%1;}")
						      .arg(kNetColor[i]));
			top->addWidget(net[i]);
			connect(net[i], &QPushButton::toggled, this, [this]() { nets_changed(); });
		}
		top->addStretch(1);
		top->addWidget(scene_button());
		top->addWidget(font_buttons(true));
		auto *close_btn = new QPushButton("✕");
		close_btn->setObjectName("chip");
		close_btn->setFixedWidth(30);
		close_btn->setToolTip(T("Panel.LecturaSalir"));
		top->addWidget(close_btn);
		v->addLayout(top);
		list = new ChatList(SLOT_PROMPT, false, nullptr);
		list->model.mask = c.prompt_mask;
		list->refilter();
		list->on_zoom = [](int d) { change_font(true, d); };
		list->setFrameShape(QFrame::NoFrame);
		list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff); /* solo el chat (la rueda sigue valiendo) */
		v->addWidget(list, 1);
		connect(close_btn, &QPushButton::clicked, this, [this]() { close(); });
		auto *esc = new QShortcut(QKeySequence(Qt::Key_Escape), this);
		connect(esc, &QShortcut::activated, this, [this]() { close(); });
		Store::get()->on_status.add(this, [this]() { refresh_viewers(); });
		refresh_viewers();
	}
	/* espectadores: total delante y los de cada red en su boton */
	void refresh_viewers()
	{
		long long per[TC_PLATFORM_COUNT], sum = -1;
		for (auto &x : per)
			x = -1;
		for (auto &s : Store::get()->status) {
			if (s.platform < 0 || s.platform >= TC_PLATFORM_COUNT || s.viewers < 0)
				continue;
			per[s.platform] = (per[s.platform] < 0 ? 0 : per[s.platform]) + s.viewers;
			sum = (sum < 0 ? 0 : sum) + s.viewers;
		}
		const QString sep = T("Fuente.Miles"); /* separador de miles del idioma de OBS */
		auto fmt = [&](long long n) {
			if (n < 0)
				return QString("—");
			QString d = QString::number(n), r;
			for (int i = 0; i < d.size(); i++) {
				if (i && (d.size() - i) % 3 == 0)
					r += sep;
				r += d[i];
			}
			return r;
		};
		total->setText(T("Panel.Espectadores") + " " + fmt(sum));
		for (int i = 0; i < TC_PLATFORM_COUNT; i++)
			net[i]->setText(QString("%1  %2").arg(kNetChip[i], fmt(per[i])));
	}
	/* abre a pantalla completa en esa pantalla */
	void show_on(QScreen *scr)
	{
		if (isFullScreen())
			showNormal();
		if (scr) {
			if (!windowHandle())
				create();
			windowHandle()->setScreen(scr);
			setGeometry(scr->geometry());
		}
		showFullScreen();
		raise();
		activateWindow();
		list->scrollToBottom();
		list->follow = true;
	}

private:
	void nets_changed()
	{
		int mask = 0;
		for (int i = 0; i < TC_PLATFORM_COUNT; i++)
			if (net[i]->isChecked())
				mask |= 1 << i;
		list->model.mask = mask;
		list->refilter();
		tc_config c;
		A->get_config(&c);
		c.prompt_mask = mask;
		A->set_config(&c);
	}
};

/* ------------------------------------------------------------ chat flotante */

/* Ventana pequena, sin marco y siempre encima: el chat sobre el juego o el
 * escritorio. Solo se ven los mensajes (fondo con la opacidad elegida, o las
 * tarjetas de la escena con «Diseno de escena»). Al pasar el raton aparece una
 * barra para moverla, cambiar letra y opacidad, fijarla (los clics la
 * atraviesan) y cerrarla. Esquina de abajo a la derecha: tamano. */
class FloatWindow : public QWidget {
public:
	ChatList *list;
	QWidget *bar;
	QSlider *alpha;
	QSizeGrip *grip;
	bool locked = false;

	FloatWindow() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
	{
		setAttribute(Qt::WA_DeleteOnClose, false);
		setAttribute(Qt::WA_TranslucentBackground);
		setWindowTitle("TotalChatron · " + T("Flotante.Titulo"));
		setObjectName("tcfloat");
		setStyleSheet("QWidget#tcfloat{background:transparent;}");
		setMinimumSize(220, 160);
		resize(380, 560);
		auto *v = new QVBoxLayout(this);
		v->setContentsMargins(0, 0, 0, 0);
		v->setSpacing(0);
		list = new ChatList(SLOT_FLOAT, false, this);
		list->setStyleSheet("QListView{background:transparent;border:none;}");
		list->viewport()->setAutoFillBackground(false);
		list->setAttribute(Qt::WA_TranslucentBackground);
		list->viewport()->setAttribute(Qt::WA_TranslucentBackground);
		list->setSelectionMode(QAbstractItemView::NoSelection);
		list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		list->setFocusPolicy(Qt::NoFocus);
		list->on_zoom = [](int d) { change_float_font(d); };
		v->addWidget(list, 1);

		/* barra que aparece al pasar el raton (encima del chat) */
		bar = new QWidget(this);
		bar->setObjectName("tcfloatbar");
		bar->setStyleSheet(QString(kSheet) + "QWidget#tcfloatbar{background:rgba(17,22,29,235);border-radius:8px;}"
						     "QLabel{background:transparent;}");
		bar->setCursor(Qt::SizeAllCursor);
		auto *h = new QHBoxLayout(bar);
		h->setContentsMargins(8, 5, 6, 5);
		h->setSpacing(5);
		auto *logo = new QLabel("<span style=\"color:#e6ebf0;font-weight:800;letter-spacing:1px;\">TC</span>");
		logo->setToolTip(T("Flotante.Mover"));
		h->addWidget(logo);
		h->addStretch(1);
		alpha = new QSlider(Qt::Horizontal);
		alpha->setRange(0, 100);
		alpha->setValue(g_float_alpha);
		alpha->setFixedWidth(70);
		alpha->setToolTip(T("Flotante.Opacidad"));
		alpha->setCursor(Qt::ArrowCursor);
		h->addWidget(alpha);
		auto *scene = scene_button();
		scene->setText(T("Flotante.Escena"));
		h->addWidget(scene);
		auto *minus = new QPushButton("A−");
		auto *plus = new QPushButton("A+");
		auto *lock = new QPushButton(T("Flotante.Fijar"));
		lock->setToolTip(T("Flotante.FijarAyuda"));
		auto *close_btn = new QPushButton("✕");
		close_btn->setToolTip(T("Flotante.Cerrar"));
		for (auto *b : {minus, plus, lock, close_btn}) {
			b->setObjectName("chip");
			b->setCursor(Qt::PointingHandCursor);
			h->addWidget(b);
		}
		minus->setFixedWidth(34);
		plus->setFixedWidth(34);
		close_btn->setFixedWidth(28);
		bar->hide();

		grip = new QSizeGrip(this);
		grip->setStyleSheet("background:transparent;");
		grip->setFixedSize(16, 16);
		grip->hide();

		connect(minus, &QPushButton::clicked, this, []() { change_float_font(-1); });
		connect(plus, &QPushButton::clicked, this, []() { change_float_font(+1); });
		connect(lock, &QPushButton::clicked, this, [this]() { set_locked(true); });
		connect(close_btn, &QPushButton::clicked, this, [this]() { close_by_user(); });
		connect(alpha, &QSlider::valueChanged, this, [this](int a) {
			g_float_alpha = a;
			list->viewport()->update();
		});
		connect(alpha, &QSlider::sliderReleased, this, [this]() { save(false); });

		tc_config c;
		A->get_config(&c);
		if (c.float_geom[0])
			restoreGeometry(QByteArray::fromBase64(QByteArray(c.float_geom)));
	}

	void open()
	{
		set_locked(false);
		show();
		raise();
		list->scrollToBottom();
		list->follow = true;
		save(true);
	}

	/* fijada: los clics pasan al juego o al escritorio (se quita desde el panel) */
	void set_locked(bool on)
	{
		if (on == locked)
			return;
		locked = on;
		const bool vis = isVisible();
		setWindowFlag(Qt::WindowTransparentForInput, on);
		bar->hide();
		grip->hide();
		if (vis)
			show();
		if (on_lock)
			on_lock();
	}
	std::function<void()> on_lock;

	/* guarda si sigue abierta, la posicion y la opacidad */
	void save(bool open_now)
	{
		tc_config c;
		A->get_config(&c);
		c.float_open = open_now;
		c.float_alpha = g_float_alpha;
		QByteArray g = saveGeometry().toBase64();
		if ((size_t)g.size() < sizeof(c.float_geom))
			memcpy(c.float_geom, g.constData(), (size_t)g.size() + 1);
		A->set_config(&c);
	}

	void close_by_user()
	{
		save(false);
		hide();
		if (on_lock)
			on_lock();
	}

	static void change_float_font(int delta)
	{
		int nx = std::clamp(g_float_px + delta * 2, 10, 72);
		if (nx == g_float_px)
			return;
		g_float_px = nx;
		tc_config c;
		A->get_config(&c);
		c.float_px = g_float_px;
		A->set_config(&c);
		Store::get()->on_font();
	}

protected:
	void enterEvent(QEnterEvent *) override
	{
		if (locked)
			return;
		place_bar();
		bar->show();
		bar->raise();
		grip->show();
		grip->raise();
	}
	void leaveEvent(QEvent *) override
	{
		if (rect().contains(mapFromGlobal(QCursor::pos())))
			return; /* el raton esta sobre un boton de la barra */
		bar->hide();
		grip->hide();
	}
	void resizeEvent(QResizeEvent *e) override
	{
		QWidget::resizeEvent(e);
		place_bar();
	}
	void paintEvent(QPaintEvent *) override
	{
		/* marco suave solo con el raton encima (para ver donde esta) */
		if (bar->isVisible()) {
			QPainter p(this);
			p.setRenderHint(QPainter::Antialiasing);
			p.setPen(QPen(QColor(62, 143, 214, 160), 1.5));
			p.setBrush(QColor(17, 22, 29, 40));
			p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 8, 8);
		}
	}
	bool eventFilter(QObject *o, QEvent *e) override
	{
		/* arrastrar desde la barra mueve la ventana */
		if (o == bar && e->type() == QEvent::MouseButtonPress) {
			auto *me = static_cast<QMouseEvent *>(e);
			if (me->button() == Qt::LeftButton && windowHandle()) {
				windowHandle()->startSystemMove();
				return true;
			}
		}
		if (o == bar && e->type() == QEvent::MouseButtonRelease)
			QTimer::singleShot(200, this, [this]() { save(isVisible()); });
		return QWidget::eventFilter(o, e);
	}
	void showEvent(QShowEvent *e) override
	{
		QWidget::showEvent(e);
		bar->installEventFilter(this);
	}
	void hideEvent(QHideEvent *e) override
	{
		QWidget::hideEvent(e);
		bar->hide();
		grip->hide();
	}

private:
	void place_bar()
	{
		bar->adjustSize();
		bar->setGeometry(4, 4, width() - 8, bar->sizeHint().height());
		grip->move(width() - grip->width(), height() - grip->height());
		update();
	}
};

QPointer<FloatWindow> g_float; /* uno solo para la ventana y el panel acoplable */
Listeners<> g_float_changed;  /* se abrio, se cerro o se fijo */

FloatWindow *float_window()
{
	if (!g_float) {
		g_float = new FloatWindow();
		g_float->on_lock = []() { g_float_changed(); };
	}
	return g_float;
}

bool float_visible()
{
	return g_float && g_float->isVisible();
}

/* Boton «Chat flotante»: abre o cierra; si esta fijado, lo suelta */
QPushButton *float_button(bool small = false)
{
	auto *b = new QPushButton(small ? QString("❐") : T("Flotante.Boton"));
	b->setObjectName("chip");
	b->setCheckable(true);
	b->setCursor(Qt::PointingHandCursor);
	if (small)
		b->setFixedWidth(36);
	b->setStyleSheet("QPushButton:checked{background:#3e8fd6;color:#fff;border-color:#3e8fd6;}");
	QPointer<QPushButton> pb(b);
	auto sync = [pb, small]() {
		if (!pb)
			return;
		QSignalBlocker blk(pb);
		const bool vis = float_visible();
		const bool lk = vis && g_float->locked;
		pb->setChecked(vis);
		if (!small)
			pb->setText(lk ? T("Flotante.Soltar") : T("Flotante.Boton"));
		pb->setToolTip(lk ? T("Flotante.SoltarAyuda") : T("Flotante.BotonAyuda"));
	};
	QObject::connect(b, &QPushButton::clicked, b, [sync]() {
		if (float_visible() && g_float->locked)
			g_float->set_locked(false);
		else if (float_visible())
			g_float->close_by_user();
		else
			float_window()->open();
		g_float_changed();
		sync();
	});
	g_float_changed.add(b, sync);
	sync();
	return b;
}

/* ------------------------------------------------------------ ventana */

QPointer<PrompterWindow> g_prompter; /* una sola, aunque se cierre el panel */

class PanelWindow : public QWidget {
public:
	PanelWindow() : QWidget(nullptr, Qt::Window)
	{
		setAttribute(Qt::WA_DeleteOnClose, false);
		setWindowTitle("TotalChatron · " + T("Panel.Titulo"));
		setObjectName("tcpanel");
		setStyleSheet(kSheet);
		resize(1280, 800);
		setMinimumSize(900, 560);
		auto *v = new QVBoxLayout(this);
		v->setContentsMargins(0, 0, 0, 0);
		v->setSpacing(0);

		/* cabecera: estado de cada red + voz, pausar, limpiar */
		auto *head = new QWidget();
		head->setStyleSheet("background:#151b23;");
		auto *hh = new QHBoxLayout(head);
		hh->setContentsMargins(14, 10, 14, 10);
		auto *logo = new QLabel("<span style=\"color:#e6ebf0;font-weight:800;font-size:16px;letter-spacing:1px;\">"
					"TOTALCHA</span><span style=\"color:#3e8fd6;font-weight:800;font-size:16px;"
					"letter-spacing:1px;\">TRON</span>");
		hh->addWidget(logo);
		hh->addSpacing(14);
		status_box = new QHBoxLayout();
		status_box->setSpacing(8);
		hh->addLayout(status_box);
		hh->addStretch(1);
		voice_btn = new QPushButton();
		voice_btn->setCheckable(true);
		hh->addWidget(voice_btn);
		pause_btn = new QPushButton();
		pause_btn->setCheckable(true);
		hh->addWidget(pause_btn);
		auto *clear_btn = new QPushButton(T("Panel.Limpiar"));
		clear_btn->setToolTip(T("Panel.LimpiarAyuda"));
		hh->addWidget(clear_btn);
		v->addWidget(head);

		tabs = new QTabWidget();
		tabs->addTab(build_chat(), T("Pestana.Chat"));
		tabs->addTab(build_live(), T("Pestana.Directo"));
		tabs->addTab(build_styles(), T("Pestana.Estilos"));
		tabs->addTab(build_platforms(), T("Pestana.Plataformas"));
		tabs->addTab(build_voice(), T("Pestana.Voz"));
		tabs->addTab(build_filters(), T("Pestana.Filtros"));
		tabs->addTab(build_history(), T("Pestana.Historial"));
		tabs->addTab(build_poll(), T("Pestana.Encuesta"));
		v->addWidget(tabs, 1);

		/* pie: version, guia y actualizaciones */
		auto *foot = new QWidget();
		foot->setStyleSheet("background:#151b23;");
		auto *fh = new QHBoxLayout(foot);
		fh->setContentsMargins(14, 4, 14, 4);
		auto *ver = new QLabel(u8(A->footer()));
		ver->setObjectName("hint");
		fh->addWidget(ver);
		fh->addStretch(1);
		auto *guide = new QPushButton(T("Panel.Guia"));
		guide->setObjectName("link");
		auto *upd = new QPushButton(T("Panel.Actualizaciones"));
		upd->setObjectName("link");
		fh->addWidget(guide);
		fh->addWidget(upd);
		v->addWidget(foot);

		connect(guide, &QPushButton::clicked, this, []() { A->open_guide(); });
		connect(upd, &QPushButton::clicked, this, []() { A->check_updates(); });
		connect(pause_btn, &QPushButton::toggled, this, [this](bool on) {
			A->set_paused(on);
			refresh_header();
		});
		connect(clear_btn, &QPushButton::clicked, this, []() { A->clear(); });
		connect(voice_btn, &QPushButton::toggled, this, [this](bool on) {
			tc_config c;
			A->get_config(&c);
			c.voice_on = on;
			A->set_config(&c);
			load_config();
		});
		auto *st = Store::get();
		st->on_status.add(this, [this]() { refresh_status(); });
		st->on_new.add(this, [this](int) {
			filters->update_counts();
			if (activity->isVisible())
				refresh_activity();
		});
		load_config();
		refresh_header();
		refresh_status();
		/* pruebas automaticas (capturas de la guia) */
		if (const char *t = getenv("TOTALCHATRON_PESTANA"))
			tabs->setCurrentIndex(atoi(t));
		if (getenv("TOTALCHATRON_LECTURA")) /* lectura a pantalla completa */
			QTimer::singleShot(1500, this, [this]() {
				open_prompter(screen());
				/* =ocultar: se cierra el panel y la lectura debe seguir */
				if (!strcmp(getenv("TOTALCHATRON_LECTURA"), "ocultar"))
					QTimer::singleShot(1500, this, [this]() { hide(); });
			});
		if (getenv("TOTALCHATRON_SELECCIONAR"))
			QTimer::singleShot(4000, this, [this]() {
				int n = list->model.rowCount();
				if (n > 2)
					list->setCurrentIndex(list->model.index(n - 3));
			});
	}

private:
	QTabWidget *tabs;
	ChatList *live_list = nullptr;
	QHBoxLayout *status_box;
	QPushButton *voice_btn, *pause_btn;
	FilterBar *filters;
	ChatList *list;
	QPushButton *to_end;
	QWidget *activity;
	QLabel *act_rate, *act_top, *act_events;
	/* mensaje seleccionado */
	QLabel *sel_head, *sel_text;
	QPushButton *sel_buttons[4];
	uint64_t sel_seq = 0;
	/* estilos */
	QComboBox *style_cb, *bg_cb, *side_style, *side_bg;
	QSpinBox *size_sb, *max_sb;
	QCheckBox *events_cb;
	QLabel *style_preview, *src_info;
	/* plataformas */
	QWidget *ch_rows_box;
	QVBoxLayout *ch_rows;
	struct ChRow {
		QComboBox *net;
		QLineEdit *name;
		QLineEdit *key; /* clave de la API (solo Starvios) */
		QLabel *key_link;
		QCheckBox *on;
		QWidget *w;
	};
	std::vector<ChRow> ch;
	QCheckBox *show_net[TC_PLATFORM_COUNT];
	/* voz */
	QCheckBox *voice_on;
	QButtonGroup *voice_mode, *side_mode;
	QSlider *voice_rate, *voice_vol;
	QCheckBox *voice_names, *side_voice;
	QComboBox *voice_name;
	/* filtros */
	QCheckBox *f_cmd, *f_bots, *f_links;
	QPlainTextEdit *f_words, *f_users;
	/* historial */
	ChatList *events_list;
	bool loading = false;

	QWidget *build_chat()
	{
		auto *w = new QWidget();
		auto *h = new QHBoxLayout(w);
		h->setContentsMargins(0, 0, 0, 0);
		h->setSpacing(0);

		/* columna central: filtros, busqueda, lista, ir al final */
		auto *mid = new QWidget();
		auto *mv = new QVBoxLayout(mid);
		mv->setContentsMargins(14, 10, 14, 10);
		auto *top = new QHBoxLayout();
		filters = new FilterBar(true);
		top->addWidget(filters, 1);
		auto *search = new QLineEdit();
		search->setPlaceholderText(T("Panel.Buscar"));
		search->setClearButtonEnabled(true);
		search->setFixedWidth(220);
		top->addWidget(search);
		top->addWidget(scene_button());
		top->addWidget(font_buttons(false));
		mv->addLayout(top);
		list = new ChatList(SLOT_CHAT, false, nullptr);
		list->on_zoom = [](int d) { change_font(false, d); };
		mv->addWidget(list, 1);
		auto *bottom = new QHBoxLayout();
		auto *test = new QPushButton(T("Panel.Probar"));
		test->setToolTip(T("Panel.ProbarAyuda"));
		bottom->addWidget(test);
		bottom->addWidget(float_button());
		bottom->addStretch(1);
		to_end = new QPushButton(T("Panel.IrAlFinal"));
		to_end->setVisible(false);
		bottom->addWidget(to_end);
		mv->addLayout(bottom);
		h->addWidget(mid, 1);

		/* columna derecha: seleccionado, en escena, voz */
		auto *side = new QWidget();
		side->setFixedWidth(360);
		side->setStyleSheet("QWidget{background:#141a22;}");
		auto *sv = new QVBoxLayout(side);
		sv->setContentsMargins(14, 12, 14, 12);
		sv->setSpacing(8);
		sv->addWidget(section(T("Panel.Seleccionado")));
		auto *sc = card();
		auto *scv = new QVBoxLayout(sc);
		sel_head = new QLabel(T("Panel.NadaSeleccionado"));
		sel_head->setObjectName("hint");
		sel_text = new QLabel();
		sel_text->setWordWrap(true);
		scv->addWidget(sel_head);
		scv->addWidget(sel_text);
		auto *grid = new QGridLayout();
		const char *keys[4] = {"Panel.Destacar", "Panel.Leer", "Panel.Ocultar", "Panel.Silenciar"};
		for (int i = 0; i < 4; i++) {
			sel_buttons[i] = new QPushButton(T(keys[i]));
			sel_buttons[i]->setEnabled(false);
			grid->addWidget(sel_buttons[i], i / 2, i % 2);
		}
		sel_buttons[0]->setObjectName("primary");
		sel_buttons[3]->setObjectName("danger");
		scv->addLayout(grid);
		sv->addWidget(sc);

		sv->addWidget(section(T("Panel.EnEscena")));
		auto *ec = card();
		auto *ecv = new QVBoxLayout(ec);
		src_info = new QLabel();
		src_info->setWordWrap(true);
		src_info->setObjectName("hint");
		ecv->addWidget(src_info);
		auto *add_src = new QPushButton(T("Panel.AnadirFuente"));
		ecv->addWidget(add_src);
		auto *add_viewers = new QPushButton(T("Panel.AnadirEspectadores"));
		add_viewers->setToolTip(T("Panel.AnadirEspectadoresAyuda"));
		ecv->addWidget(add_viewers);
		connect(add_viewers, &QPushButton::clicked, this, []() { A->add_extra_source(2); });
		auto *row = new QHBoxLayout();
		side_style = new QComboBox();
		side_bg = new QComboBox();
		row->addWidget(side_style, 1);
		row->addWidget(side_bg, 1);
		ecv->addLayout(row);
		sv->addWidget(ec);

		sv->addWidget(section(T("Pestana.Voz")));
		auto *vc = card();
		auto *vcv = new QVBoxLayout(vc);
		side_voice = new QCheckBox(T("Voz.Activar"));
		vcv->addWidget(side_voice);
		auto *mrow = new QHBoxLayout();
		side_mode = new QButtonGroup(vc);
		const char *mk[3] = {"Voz.Todo", "Voz.SoloEventos", "Voz.ModsSubs"};
		for (int i = 0; i < 3; i++) {
			auto *b = new QPushButton(T(mk[i]));
			b->setCheckable(true);
			b->setObjectName("chip");
			side_mode->addButton(b, i);
			mrow->addWidget(b);
		}
		vcv->addLayout(mrow);
		sv->addWidget(vc);
		sv->addStretch(1);
		h->addWidget(side);

		/* columna Actividad (solo con la ventana grande) */
		activity = new QWidget();
		activity->setFixedWidth(300);
		activity->setStyleSheet("QWidget{background:#141a22;}");
		auto *av = new QVBoxLayout(activity);
		av->setContentsMargins(14, 12, 14, 12);
		av->addWidget(section(T("Panel.Actividad")));
		act_rate = new QLabel();
		act_rate->setTextFormat(Qt::RichText);
		av->addWidget(act_rate);
		av->addWidget(section(T("Panel.QuienEscribe")));
		act_top = new QLabel();
		act_top->setTextFormat(Qt::RichText);
		av->addWidget(act_top);
		av->addWidget(section(T("Panel.EventosDirecto")));
		act_events = new QLabel();
		act_events->setTextFormat(Qt::RichText);
		act_events->setWordWrap(true);
		av->addWidget(act_events);
		av->addStretch(1);
		activity->setVisible(false);
		h->addWidget(activity);

		filters->changed = [this](int f, bool ev) {
			list->model.filter = f;
			list->model.only_events = ev;
			list->refilter();
		};
		connect(search, &QLineEdit::textChanged, this, [this](const QString &s) {
			list->model.search = s.trimmed();
			list->refilter();
		});
		list->on_follow_changed = [this]() { to_end->setVisible(!list->follow); };
		connect(to_end, &QPushButton::clicked, this, [this]() {
			list->scrollToBottom();
			list->follow = true;
			to_end->setVisible(false);
		});
		connect(test, &QPushButton::clicked, this, []() {
			static int n = 0;
			A->test_message(n % TC_PLATFORM_COUNT, n % 5 == 3 ? TC_EV_PAID : n % 5 == 4 ? TC_EV_NOTICE : TC_EV_CHAT);
			n++;
		});
		connect(list->selectionModel(), &QItemSelectionModel::currentChanged, this, [this]() { refresh_selected(); });
		connect(sel_buttons[0], &QPushButton::clicked, this, [this]() {
			if (A->highlight(sel_seq))
				mark_selected(false, true);
		});
		connect(sel_buttons[1], &QPushButton::clicked, this, [this]() { A->speak(sel_seq); });
		connect(sel_buttons[2], &QPushButton::clicked, this, [this]() {
			if (A->hide(sel_seq))
				mark_selected(true, false);
		});
		connect(sel_buttons[3], &QPushButton::clicked, this, [this]() {
			Msg *m = list->selected();
			if (m && A->mute_user(sel_seq)) {
				QString user = u8(m->m.user);
				for (auto &x : Store::get()->msgs)
					if (u8(x->m.user) == user && x->m.platform == m->m.platform) {
						x->m.hidden = true;
						x->dirty();
					}
				list->viewport()->update();
				load_config();
			}
		});
		connect(add_src, &QPushButton::clicked, this, [this]() {
			A->add_source_to_current_scene();
			refresh_header();
		});
		connect(side_voice, &QCheckBox::toggled, this, [this](bool on) {
			if (loading)
				return;
			tc_config c;
			A->get_config(&c);
			c.voice_on = on;
			A->set_config(&c);
			load_config();
		});
		connect(side_mode, &QButtonGroup::idClicked, this, [this](int id) {
			tc_config c;
			A->get_config(&c);
			c.voice_mode = id;
			A->set_config(&c);
			load_config();
		});
		return w;
	}

	void fill_style_combos(QComboBox *st, QComboBox *bg)
	{
		static const char *styles[] = {"tactico", "neon", "capsulas", "rafaga", "visor", "columna",
					       "teletipo", "terminal", "holo", "vanguardia", "escuadra"};
		static const char *bgs[] = {"placa", "vidrio", "capsula", "ventana", "sin", "filo",
					    "horizonte", "malecon", "metropolis", "circuito", "arcade", "interferencia",
					    "corchetes", "rejilla", "holo", "carbono", "esquirla", "parte"};
		for (const char *s : styles)
			st->addItem(T((std::string("Estilo.") + s).c_str()), s);
		for (const char *b : bgs)
			bg->addItem(T((std::string("Fondo.") + b).c_str()), b);
	}

	QWidget *build_styles()
	{
		auto *w = new QWidget();
		auto *g = new QGridLayout(w);
		g->setContentsMargins(18, 16, 18, 16);
		g->setHorizontalSpacing(14);
		g->setVerticalSpacing(10);
		style_cb = new QComboBox();
		bg_cb = new QComboBox();
		fill_style_combos(style_cb, bg_cb);
		fill_style_combos(side_style, side_bg);
		size_sb = new QSpinBox();
		size_sb->setRange(12, 40);
		size_sb->setSuffix(" px");
		max_sb = new QSpinBox();
		max_sb->setRange(1, 30);
		events_cb = new QCheckBox(T("Estilos.Eventos"));
		int r = 0;
		g->addWidget(section(T("Estilos.Fuente")), r++, 0, 1, 2);
		g->addWidget(new QLabel(T("Estilos.Estilo")), r, 0);
		g->addWidget(style_cb, r++, 1);
		g->addWidget(new QLabel(T("Estilos.Fondo")), r, 0);
		g->addWidget(bg_cb, r++, 1);
		g->addWidget(new QLabel(T("Estilos.Tamano")), r, 0);
		g->addWidget(size_sb, r++, 1);
		g->addWidget(new QLabel(T("Estilos.Maximo")), r, 0);
		g->addWidget(max_sb, r++, 1);
		g->addWidget(events_cb, r++, 0, 1, 2);
		auto *hint = new QLabel(T("Estilos.Ayuda"));
		hint->setObjectName("hint");
		hint->setWordWrap(true);
		g->addWidget(hint, r++, 0, 1, 2);
		g->setRowStretch(r, 1);
		style_preview = new QLabel();
		style_preview->setAlignment(Qt::AlignCenter);
		style_preview->setMinimumSize(420, 300);
		g->addWidget(style_preview, 0, 2, r + 1, 1);
		g->setColumnStretch(2, 1);

		auto save = [this]() {
			if (loading)
				return;
			tc_config c;
			A->get_config(&c);
			copy_to(c.style, sizeof(c.style), style_cb->currentData().toString());
			copy_to(c.background, sizeof(c.background), bg_cb->currentData().toString());
			c.font_px = size_sb->value();
			c.max_msgs = max_sb->value();
			c.show_events = events_cb->isChecked();
			A->set_config(&c);
			load_config();
		};
		connect(style_cb, QOverload<int>::of(&QComboBox::currentIndexChanged), this, save);
		connect(bg_cb, QOverload<int>::of(&QComboBox::currentIndexChanged), this, save);
		connect(size_sb, QOverload<int>::of(&QSpinBox::valueChanged), this, save);
		connect(max_sb, QOverload<int>::of(&QSpinBox::valueChanged), this, save);
		connect(events_cb, &QCheckBox::toggled, this, save);
		auto side_save = [this]() {
			if (loading)
				return;
			tc_config c;
			A->get_config(&c);
			copy_to(c.style, sizeof(c.style), side_style->currentData().toString());
			copy_to(c.background, sizeof(c.background), side_bg->currentData().toString());
			A->set_config(&c);
			load_config();
		};
		connect(side_style, QOverload<int>::of(&QComboBox::currentIndexChanged), this, side_save);
		connect(side_bg, QOverload<int>::of(&QComboBox::currentIndexChanged), this, side_save);
		return w;
	}

	QWidget *build_platforms()
	{
		auto *w = new QWidget();
		auto *v = new QVBoxLayout(w);
		v->setContentsMargins(18, 16, 18, 16);
		v->addWidget(section(T("Plataformas.Canales")));
		auto *hint = new QLabel(T("Plataformas.Ayuda"));
		hint->setObjectName("hint");
		hint->setWordWrap(true);
		v->addWidget(hint);
		ch_rows_box = new QWidget();
		ch_rows = new QVBoxLayout(ch_rows_box);
		ch_rows->setContentsMargins(0, 0, 0, 0);
		v->addWidget(ch_rows_box);
		auto *btns = new QHBoxLayout();
		auto *add = new QPushButton(T("Plataformas.Anadir"));
		auto *apply = new QPushButton(T("Plataformas.Guardar"));
		apply->setObjectName("primary");
		btns->addWidget(add);
		btns->addStretch(1);
		btns->addWidget(apply);
		v->addLayout(btns);
		auto *warn = new QLabel(T("Plataformas.NoOficial"));
		warn->setObjectName("hint");
		warn->setWordWrap(true);
		v->addWidget(warn);
		v->addSpacing(10);
		v->addWidget(section(T("Plataformas.Mostrar")));
		auto *nets = new QHBoxLayout();
		for (int i = 0; i < TC_PLATFORM_COUNT; i++) {
			show_net[i] = new QCheckBox(kNetName[i]);
			nets->addWidget(show_net[i]);
			connect(show_net[i], &QCheckBox::toggled, this, [this, i](bool on) {
				if (loading)
					return;
				tc_config c;
				A->get_config(&c);
				c.show_platform[i] = on;
				A->set_config(&c);
			});
		}
		nets->addStretch(1);
		v->addLayout(nets);
		v->addStretch(1);
		connect(add, &QPushButton::clicked, this, [this]() {
			if (ch.size() < TC_MAX_CHANNELS)
				add_row(TC_TWITCH, "", true);
		});
		connect(apply, &QPushButton::clicked, this, [this]() { save_channels(); });
		return w;
	}

	void add_row(int platform, const QString &name, bool on, const QString &key = QString())
	{
		ChRow r;
		r.w = new QWidget();
		auto *outer = new QVBoxLayout(r.w);
		outer->setContentsMargins(0, 2, 0, 2);
		outer->setSpacing(3);
		auto *h = new QHBoxLayout();
		h->setContentsMargins(0, 0, 0, 0);
		r.net = new QComboBox();
		for (int i = 0; i < TC_PLATFORM_COUNT; i++)
			r.net->addItem(kNetName[i]);
		r.net->setCurrentIndex(platform);
		r.name = new QLineEdit(name);
		r.on = new QCheckBox(T("Plataformas.Activo"));
		r.on->setChecked(on);
		auto *del = new QPushButton("✕");
		del->setFixedWidth(36);
		/* Starvios: clave opcional de su API oficial (follows y respaldo) */
		auto *kh = new QHBoxLayout();
		kh->setContentsMargins(0, 0, 0, 0);
		r.key = new QLineEdit(key);
		r.key->setEchoMode(QLineEdit::Password);
		r.key->setPlaceholderText(T("Plataformas.ClaveStarvios"));
		r.key->setToolTip(T("Plataformas.ClaveStarviosAyuda"));
		r.key_link = new QLabel(QString("<a href=\"https://starvios.com/apps/developers\" style=\"color:#e07bc8\">%1</a>")
						.arg(T("Plataformas.CrearClave")));
		r.key_link->setOpenExternalLinks(true);
		r.key_link->setToolTip(T("Plataformas.ClaveStarviosAyuda"));
		kh->addSpacing(r.net->sizeHint().width() + 6);
		kh->addWidget(r.key, 1);
		kh->addWidget(r.key_link);
		auto *key_row = new QWidget();
		key_row->setLayout(kh);
		auto upd_ph = [r, key_row]() {
			const char *ph[TC_PLATFORM_COUNT] = {"Plataformas.EjTwitch", "Plataformas.EjKick", "Plataformas.EjYouTube",
							     "Plataformas.EjTikTok", "Plataformas.EjStarvios"};
			int i = r.net->currentIndex();
			r.name->setPlaceholderText(T(ph[i >= 0 && i < TC_PLATFORM_COUNT ? i : 0]));
			key_row->setVisible(i == TC_STARVIOS);
		};
		upd_ph();
		connect(r.net, QOverload<int>::of(&QComboBox::currentIndexChanged), r.w, upd_ph);
		h->addWidget(r.net);
		h->addWidget(r.name, 1);
		h->addWidget(r.on);
		h->addWidget(del);
		outer->addLayout(h);
		outer->addWidget(key_row);
		ch_rows->addWidget(r.w);
		QWidget *rw = r.w;
		connect(del, &QPushButton::clicked, this, [this, rw]() {
			for (size_t i = 0; i < ch.size(); i++)
				if (ch[i].w == rw) {
					ch.erase(ch.begin() + i);
					break;
				}
			rw->deleteLater();
		});
		ch.push_back(r);
	}

	void save_channels()
	{
		tc_config c;
		A->get_config(&c);
		c.num_ch = 0;
		for (auto &r : ch) {
			QString name = r.name->text().trimmed();
			if (name.isEmpty() || c.num_ch >= TC_MAX_CHANNELS)
				continue;
			tc_channel_cfg &x = c.ch[c.num_ch++];
			x.platform = r.net->currentIndex();
			copy_to(x.channel, sizeof(x.channel), name);
			copy_to(x.key, sizeof(x.key), x.platform == TC_STARVIOS ? r.key->text().trimmed() : QString());
			x.enabled = r.on->isChecked();
		}
		A->set_config(&c);
		load_config();
	}

	/* Rellena el desplegable de voces sin perder la elegida */
	void fill_voices()
	{
		char name[256];
		int n = 0;
		while (A->voice_at(n, name, sizeof(name)))
			n++;
		if (n == voice_name->count() - 1)
			return;
		bool was = loading;
		loading = true;
		while (voice_name->count() > 1)
			voice_name->removeItem(1);
		for (int i = 0; i < n && A->voice_at(i, name, sizeof(name)); i++)
			voice_name->addItem(u8(name));
		tc_config c;
		A->get_config(&c);
		int vi = c.voice[0] ? voice_name->findText(u8(c.voice)) : 0;
		if (vi < 0 && c.voice[0]) { /* guardada pero ya no esta: se muestra igual */
			voice_name->addItem(u8(c.voice));
			vi = voice_name->count() - 1;
		}
		voice_name->setCurrentIndex(vi < 0 ? 0 : vi);
		loading = was;
	}

	QWidget *build_voice()
	{
		auto *w = new QWidget();
		auto *g = new QGridLayout(w);
		g->setContentsMargins(18, 16, 18, 16);
		g->setVerticalSpacing(10);
		int r = 0;
		g->addWidget(section(T("Pestana.Voz")), r++, 0, 1, 2);
		voice_on = new QCheckBox(T("Voz.Activar"));
		g->addWidget(voice_on, r++, 0, 1, 2);
		g->addWidget(new QLabel(T("Voz.Leer")), r, 0);
		auto *mrow = new QHBoxLayout();
		voice_mode = new QButtonGroup(w);
		const char *mk[3] = {"Voz.Todo", "Voz.SoloEventos", "Voz.ModsSubs"};
		for (int i = 0; i < 3; i++) {
			auto *b = new QPushButton(T(mk[i]));
			b->setCheckable(true);
			voice_mode->addButton(b, i);
			mrow->addWidget(b);
		}
		mrow->addStretch(1);
		g->addLayout(mrow, r++, 1);
		g->addWidget(new QLabel(T("Voz.Voz")), r, 0);
		voice_name = new QComboBox();
		voice_name->addItem(T("Voz.DelSistema"));
		fill_voices();
		/* la lista la prepara la voz en segundo plano al abrir OBS */
		QTimer::singleShot(3000, this, [this]() { fill_voices(); });
		auto *vrow = new QHBoxLayout();
		vrow->addWidget(voice_name, 1);
		auto *test_btn = new QPushButton(T("Voz.Probar"));
		connect(test_btn, &QPushButton::clicked, this, []() { A->voice_test(); });
		vrow->addWidget(test_btn);
		g->addLayout(vrow, r++, 1);
		g->addWidget(new QLabel(T("Voz.Velocidad")), r, 0);
		voice_rate = new QSlider(Qt::Horizontal);
		voice_rate->setRange(-10, 10);
		g->addWidget(voice_rate, r++, 1);
		g->addWidget(new QLabel(T("Voz.Volumen")), r, 0);
		voice_vol = new QSlider(Qt::Horizontal);
		voice_vol->setRange(0, 100);
		g->addWidget(voice_vol, r++, 1);
		voice_names = new QCheckBox(T("Voz.Nombres"));
		g->addWidget(voice_names, r++, 0, 1, 2);
		auto *hint = new QLabel(T("Voz.Ayuda"));
		hint->setObjectName("hint");
		hint->setWordWrap(true);
		g->addWidget(hint, r++, 0, 1, 2);
		g->setRowStretch(r, 1);
		g->setColumnStretch(1, 1);
		auto save = [this]() {
			if (loading)
				return;
			tc_config c;
			A->get_config(&c);
			c.voice_on = voice_on->isChecked();
			c.voice_mode = std::max(0, voice_mode->checkedId());
			c.voice_rate = voice_rate->value();
			c.voice_volume = voice_vol->value();
			c.voice_names = voice_names->isChecked();
			snprintf(c.voice, sizeof(c.voice), "%s",
				 voice_name->currentIndex() > 0 ? voice_name->currentText().toUtf8().constData() : "");
			A->set_config(&c);
			load_config();
		};
		connect(voice_on, &QCheckBox::toggled, this, save);
		connect(voice_mode, &QButtonGroup::idClicked, this, save);
		connect(voice_rate, &QSlider::sliderReleased, this, save);
		connect(voice_vol, &QSlider::sliderReleased, this, save);
		connect(voice_names, &QCheckBox::toggled, this, save);
		connect(voice_name, QOverload<int>::of(&QComboBox::activated), this, save);
		return w;
	}

	QWidget *build_filters()
	{
		auto *w = new QWidget();
		auto *v = new QVBoxLayout(w);
		v->setContentsMargins(18, 16, 18, 16);
		v->addWidget(section(T("Pestana.Filtros")));
		f_cmd = new QCheckBox(T("Filtros.Comandos"));
		f_bots = new QCheckBox(T("Filtros.Bots"));
		f_links = new QCheckBox(T("Filtros.Enlaces"));
		v->addWidget(f_cmd);
		v->addWidget(f_bots);
		v->addWidget(f_links);
		v->addWidget(new QLabel(T("Filtros.Palabras")));
		f_words = new QPlainTextEdit();
		f_words->setMaximumHeight(80);
		v->addWidget(f_words);
		v->addWidget(new QLabel(T("Filtros.Usuarios")));
		f_users = new QPlainTextEdit();
		f_users->setMaximumHeight(80);
		v->addWidget(f_users);
		auto *row = new QHBoxLayout();
		auto *hint = new QLabel(T("Filtros.Ayuda"));
		hint->setObjectName("hint");
		hint->setWordWrap(true);
		row->addWidget(hint, 1);
		auto *save_btn = new QPushButton(T("Filtros.Guardar"));
		save_btn->setObjectName("primary");
		row->addWidget(save_btn);
		v->addLayout(row);
		v->addStretch(1);
		auto save = [this]() {
			if (loading)
				return;
			tc_config c;
			A->get_config(&c);
			c.hide_commands = f_cmd->isChecked();
			c.hide_bots = f_bots->isChecked();
			c.hide_links = f_links->isChecked();
			copy_to(c.blocked_words, sizeof(c.blocked_words), f_words->toPlainText().replace('\n', ','));
			copy_to(c.blocked_users, sizeof(c.blocked_users),
				f_users->toPlainText().replace('\n', ',').toLower());
			A->set_config(&c);
			load_config();
		};
		connect(f_cmd, &QCheckBox::toggled, this, save);
		connect(f_bots, &QCheckBox::toggled, this, save);
		connect(f_links, &QCheckBox::toggled, this, save);
		connect(save_btn, &QPushButton::clicked, this, save);
		return w;
	}

	/* En directo: solo el chat, a lo ancho y con letra grande, para leerlo de
	 * un vistazo con la ventana maximizada o a pantalla completa */
	QWidget *build_live()
	{
		auto *w = new QWidget();
		auto *v = new QVBoxLayout(w);
		v->setContentsMargins(12, 10, 12, 10);
		auto *top = new QHBoxLayout();
		auto *filters = new FilterBar(false);
		top->addWidget(filters, 1);
		top->addWidget(scene_button());
		top->addWidget(float_button());
		top->addWidget(font_buttons(true));
		auto *full = new QPushButton(T("Panel.PantallaCompleta"));
		full->setToolTip(T("Panel.PantallaCompletaAyuda"));
		top->addWidget(full);
		v->addLayout(top);
		live_list = new ChatList(SLOT_LIVE, false, nullptr);
		live_list->on_zoom = [](int d) { change_font(true, d); };
		v->addWidget(live_list, 1);
		auto *bottom = new QHBoxLayout();
		auto *hint = new QLabel(T("Panel.DirectoAyuda"));
		hint->setObjectName("hint");
		bottom->addWidget(hint, 1);
		auto *end = new QPushButton(T("Panel.IrAlFinal"));
		end->setVisible(false);
		bottom->addWidget(end);
		v->addLayout(bottom);
		filters->changed = [this](int f, bool ev) {
			live_list->model.filter = f;
			live_list->model.only_events = ev;
			live_list->refilter();
		};
		live_list->on_follow_changed = [this, end]() { end->setVisible(!live_list->follow); };
		connect(end, &QPushButton::clicked, this, [this]() {
			live_list->scrollToBottom();
			live_list->follow = true;
			live_list->on_follow_changed();
		});
		connect(full, &QPushButton::clicked, this, [this, full]() {
			auto screens = QGuiApplication::screens();
			if (screens.size() < 2) {
				open_prompter(screen());
				return;
			}
			/* varios monitores: se elige en cual (p. ej. el del prompter) */
			QMenu menu(this);
			for (int i = 0; i < screens.size(); i++) {
				QScreen *sc = screens[i];
				QString name = QString(T("Panel.Pantalla")).arg(i + 1) +
					       QString(" · %1×%2").arg(sc->geometry().width()).arg(sc->geometry().height());
				if (sc == QGuiApplication::primaryScreen())
					name += " · " + T("Panel.PantallaPrincipal");
				QAction *a = menu.addAction(name);
				connect(a, &QAction::triggered, this, [this, sc]() { open_prompter(sc); });
			}
			menu.exec(full->mapToGlobal(QPoint(0, full->height())));
		});
		return w;
	}

	void open_prompter(QScreen *scr)
	{
		if (!g_prompter)
			g_prompter = new PrompterWindow();
		g_prompter->show_on(scr);
	}

	/* ---------------------------------------------------- encuesta multired */
	QLineEdit *poll_q = nullptr, *poll_opt[TC_POLL_MAX];
	QComboBox *poll_time = nullptr;
	QPushButton *poll_open = nullptr, *poll_close = nullptr, *poll_clear = nullptr, *poll_test = nullptr;
	QLabel *poll_preview = nullptr, *poll_detail = nullptr, *poll_state = nullptr, *poll_src = nullptr;
	uint32_t poll_rev = (uint32_t)-1;
	int poll_left = -2;

	QWidget *build_poll()
	{
		auto *w = new QWidget();
		auto *h = new QHBoxLayout(w);
		h->setContentsMargins(18, 16, 18, 16);
		h->setSpacing(22);
		auto *left = new QVBoxLayout();
		left->setSpacing(8);
		left->addWidget(section(T("Encuesta.Nueva")));
		poll_q = new QLineEdit();
		poll_q->setPlaceholderText(T("Encuesta.Pregunta"));
		poll_q->setMaxLength(150);
		left->addWidget(poll_q);
		for (int i = 0; i < TC_POLL_MAX; i++) {
			auto *row = new QHBoxLayout();
			auto *n = new QLabel(QString::number(i + 1));
			n->setFixedWidth(22);
			n->setAlignment(Qt::AlignCenter);
			n->setStyleSheet("background:#263041;border-radius:5px;font-weight:bold;padding:4px 0;");
			row->addWidget(n);
			poll_opt[i] = new QLineEdit();
			poll_opt[i]->setMaxLength(70);
			poll_opt[i]->setPlaceholderText(QString(T(i < 2 ? "Encuesta.Opcion" : "Encuesta.OpcionOpcional")).arg(i + 1));
			row->addWidget(poll_opt[i], 1);
			left->addLayout(row);
		}
		auto *trow = new QHBoxLayout();
		trow->addWidget(new QLabel(T("Encuesta.Duracion")));
		poll_time = new QComboBox();
		const int secs[] = {0, 30, 60, 120, 180, 300, 600};
		for (int sec : secs)
			poll_time->addItem(sec == 0 ? T("Encuesta.SinLimite")
				   : sec < 60       ? QString(T("Encuesta.Segundos")).arg(sec)
						    : QString(T("Encuesta.Minutos")).arg(sec / 60),
					   sec);
		poll_time->setCurrentIndex(3);
		trow->addWidget(poll_time, 1);
		left->addLayout(trow);
		auto *brow = new QHBoxLayout();
		poll_open = new QPushButton(T("Encuesta.Abrir"));
		poll_open->setObjectName("primary");
		poll_close = new QPushButton(T("Encuesta.CerrarVotacion"));
		poll_clear = new QPushButton(T("Encuesta.Quitar"));
		poll_clear->setToolTip(T("Encuesta.QuitarAyuda"));
		brow->addWidget(poll_open);
		brow->addWidget(poll_close);
		brow->addWidget(poll_clear);
		brow->addStretch(1);
		left->addLayout(brow);
		auto *hint = new QLabel(T("Encuesta.Ayuda"));
		hint->setObjectName("hint");
		hint->setWordWrap(true);
		left->addWidget(hint);
		left->addSpacing(6);
		left->addWidget(section(T("Encuesta.EnEscena")));
		poll_src = new QLabel();
		poll_src->setObjectName("hint");
		poll_src->setWordWrap(true);
		left->addWidget(poll_src);
		auto *srow = new QHBoxLayout();
		auto *add = new QPushButton(T("Encuesta.AnadirFuente"));
		poll_test = new QPushButton(T("Encuesta.VotoPrueba"));
		poll_test->setToolTip(T("Encuesta.VotoPruebaAyuda"));
		srow->addWidget(add);
		srow->addWidget(poll_test);
		srow->addStretch(1);
		left->addLayout(srow);
		left->addStretch(1);
		h->addLayout(left, 5);

		auto *right = new QVBoxLayout();
		right->setSpacing(8);
		right->addWidget(section(T("Encuesta.Resultados")));
		poll_state = new QLabel();
		poll_state->setStyleSheet("font-weight:600;");
		right->addWidget(poll_state);
		poll_preview = new QLabel();
		poll_preview->setAlignment(Qt::AlignLeft | Qt::AlignTop);
		poll_preview->setMinimumHeight(120);
		right->addWidget(poll_preview);
		poll_detail = new QLabel();
		poll_detail->setTextFormat(Qt::RichText);
		poll_detail->setWordWrap(true);
		right->addWidget(poll_detail);
		right->addStretch(1);
		h->addLayout(right, 6);

		connect(poll_open, &QPushButton::clicked, this, [this]() {
			QByteArray q = poll_q->text().trimmed().toUtf8();
			QByteArray o[TC_POLL_MAX];
			const char *ptr[TC_POLL_MAX];
			int n = 0;
			for (int i = 0; i < TC_POLL_MAX; i++) {
				o[i] = poll_opt[i]->text().trimmed().toUtf8();
				if (!o[i].isEmpty())
					ptr[n++] = o[i].constData();
			}
			if (n < 2) {
				poll_state->setText("<span style=\"color:#cf4655;\">" + T("Encuesta.FaltanOpciones") + "</span>");
				return;
			}
			A->poll_start(q.constData(), ptr, n, poll_time->currentData().toInt());
			if (A->extra_source_count(1) == 0)
				A->add_extra_source(1); /* primera vez: la pone en la escena actual */
			refresh_poll(true);
		});
		connect(poll_close, &QPushButton::clicked, this, [this]() {
			A->poll_stop();
			refresh_poll(true);
		});
		connect(poll_clear, &QPushButton::clicked, this, [this]() {
			A->poll_clear();
			refresh_poll(true);
		});
		connect(poll_test, &QPushButton::clicked, this, [this]() {
			A->poll_test_vote();
			refresh_poll(true);
		});
		connect(add, &QPushButton::clicked, this, [this]() {
			A->add_extra_source(1);
			refresh_poll(true);
		});
		auto *t = new QTimer(w);
		connect(t, &QTimer::timeout, this, [this]() {
			if (poll_preview->isVisible())
				refresh_poll(false);
		});
		t->start(250);
		refresh_poll(true);
		/* pruebas automaticas (capturas): "pregunta|opcion|opcion..." y votos de prueba */
		if (const char *e = getenv("TOTALCHATRON_ENCUESTA")) {
			QStringList parts = QString::fromUtf8(e).split('|');
			poll_q->setText(parts.value(0));
			for (int i = 0; i < TC_POLL_MAX; i++)
				poll_opt[i]->setText(parts.value(i + 1));
			QTimer::singleShot(1500, this, [this]() {
				poll_open->click();
				for (int i = 0; i < 37; i++)
					QTimer::singleShot(300 + i * 150, this, []() { A->poll_test_vote(); });
			});
		}
		return w;
	}

	void refresh_poll(bool force)
	{
		if (Store::stopped)
			return;
		tc_ui_poll p;
		A->poll_get(&p);
		if (!force && p.rev == poll_rev && p.seconds_left == poll_left)
			return;
		poll_rev = p.rev;
		poll_left = p.seconds_left;
		const bool open = p.state == TC_POLL_OPEN;
		poll_close->setEnabled(open);
		poll_clear->setEnabled(p.state != TC_POLL_NONE);
		poll_test->setEnabled(open);
		poll_open->setText(open ? T("Encuesta.AbrirOtra") : T("Encuesta.Abrir"));
		int ns = A->extra_source_count(1);
		poll_src->setText(ns > 0 ? QString(T("Encuesta.FuentesEnEscena")).arg(ns) : T("Encuesta.SinFuente"));
		if (p.state == TC_POLL_NONE) {
			poll_state->setText(T("Encuesta.Ninguna"));
			poll_preview->clear();
			poll_detail->clear();
			return;
		}
		QString st = open ? T("Encuesta.Abierta") : T("Encuesta.Cerrada");
		if (open && p.seconds_left >= 0)
			st += QString(" · %1:%2").arg(p.seconds_left / 60).arg(p.seconds_left % 60, 2, 10, QChar('0'));
		poll_state->setText(st);
		/* la misma tarjeta que sale en la escena */
		tc_config c;
		A->get_config(&c);
		tc_raster_style rs = {};
		rs.id = c.style;
		rs.background = c.background;
		rs.font_px = 16;
		rs.radius = 6;
		rs.bg = 0xF011161D;
		rs.text = 0xFFE6EBF0;
		rs.font_body = "Inter";
		rs.font_label = "Oswald";
		tc_raster_poll_in in = {};
		in.style = &rs;
		in.width = std::clamp(poll_preview->width(), 320, 620);
		QByteArray title = T(open ? "Encuesta.Rotulo" : "Encuesta.RotuloFin").toUtf8();
		in.title = title.constData();
		in.question = p.question;
		in.num_options = p.num_options;
		int best = -1, best_n = 0;
		bool tie = false;
		QString detail;
		for (int i = 0; i < p.num_options; i++) {
			in.options[i] = p.options[i];
			int ov = 0;
			QString per;
			for (int j = 0; j < TC_PLATFORM_COUNT; j++) {
				in.votes[i][j] = p.votes[i][j];
				ov += p.votes[i][j];
				if (p.votes[i][j] > 0)
					per += QString("&nbsp;%1&nbsp;%2").arg(chip_html(j, 12)).arg(p.votes[i][j]);
			}
			in.frac[i] = p.total > 0 ? float(ov) / float(p.total) : 0.f;
			if (ov > best_n) {
				best = i;
				best_n = ov;
				tie = false;
			} else if (ov == best_n && ov > 0) {
				tie = true;
			}
			detail += QString("<b>%1.</b> %2 — <b>%3</b>%4<br>")
					  .arg(i + 1)
					  .arg(esc(u8(p.options[i])))
					  .arg(ov)
					  .arg(per);
		}
		in.total = p.total;
		in.winner = !open && !tie ? best : -1;
		QByteArray votes = QString(T(p.total == 1 ? "Encuesta.Voto" : "Encuesta.Votos")).replace("%d", QString::number(p.total)).toUtf8();
		in.votes_text = votes.constData();
		QByteArray foot = (open ? QString(T("Encuesta.ComoVotarCorto")) : T("Encuesta.Cerrada")).toUtf8();
		in.footer = foot.constData();
		QByteArray timer = open && p.seconds_left >= 0
					   ? QString("%1:%2").arg(p.seconds_left / 60).arg(p.seconds_left % 60, 2, 10, QChar('0')).toUtf8()
					   : QByteArray();
		in.timer = timer.constData();
		tc_raster_out out = {};
		if (tc_raster_poll(TC_RASTER_ABI, &in, &out) && out.rgba) {
			QImage img(out.rgba, out.width, out.height, out.stride, QImage::Format_RGBA8888_Premultiplied);
			poll_preview->setPixmap(QPixmap::fromImage(img.copy()));
		}
		tc_raster_free(&out);
		poll_detail->setText(detail);
	}

	QWidget *build_history()
	{
		auto *w = new QWidget();
		auto *v = new QVBoxLayout(w);
		v->setContentsMargins(14, 12, 14, 12);
		auto *hint = new QLabel(T("Historial.Ayuda"));
		hint->setObjectName("hint");
		hint->setWordWrap(true);
		v->addWidget(hint);
		events_list = new ChatList(SLOT_EVENTS, false, nullptr);
		events_list->model.only_events = true;
		events_list->refilter();
		v->addWidget(events_list, 1);
		return w;
	}

	void mark_selected(bool hidden, bool highlighted)
	{
		for (auto &x : Store::get()->msgs)
			if (x->m.seq == sel_seq) {
				x->m.hidden |= hidden;
				x->m.highlighted |= highlighted;
				x->dirty();
			}
		list->viewport()->update();
		refresh_selected();
	}

	void refresh_selected()
	{
		Msg *m = list->selected();
		sel_seq = m ? m->m.seq : 0;
		for (auto *b : sel_buttons)
			b->setEnabled(m != nullptr);
		if (!m) {
			sel_head->setText(T("Panel.NadaSeleccionado"));
			sel_text->clear();
			return;
		}
		QString time = QDateTime::fromMSecsSinceEpoch(m->m.time_ms).toString("HH:mm");
		QString badge = m->m.flags & TC_F_MOD ? " <span style=\"color:#3e8fd6;\">MOD</span>"
				: m->m.flags & TC_F_SUB ? " <span style=\"color:#e9b949;\">SUB</span>"
							: QString();
		sel_head->setText(QString("%1 <b style=\"color:#e6ebf0;\">%2</b>%3 <span style=\"color:#7d8896;\">· %4</span>")
					  .arg(chip_html(m->m.platform), esc(u8(m->m.user)), badge, time));
		QString state = m->m.highlighted ? " <span style=\"color:#e9b949;\">(" + T("Panel.YaDestacado") + ")</span>"
				: m->m.hidden    ? " <span style=\"color:#cf4655;\">(" + T("Panel.YaOculto") + ")</span>"
						 : QString();
		sel_text->setText(esc(u8(m->m.text)) + state);
	}

	void refresh_status()
	{
		while (QLayoutItem *it = status_box->takeAt(0)) {
			delete it->widget();
			delete it;
		}
		auto &st = Store::get()->status;
		if (st.empty()) {
			auto *l = new QLabel(T("Panel.SinCanales"));
			l->setObjectName("hint");
			status_box->addWidget(l);
		}
		for (auto &s : st) {
			auto *l = new QLabel(QString("<span style=\"color:%1;\">●</span> %2 · %3")
						     .arg(status_color(s.status, s.enabled), kNetName[s.platform],
							  esc(u8(s.channel))));
			l->setStyleSheet("QLabel{background:#1a212b;border:1px solid #263041;border-radius:12px;"
					 "padding:4px 10px;}");
			QString tip = u8(s.text);
			l->setToolTip(tip.isEmpty() ? T(s.enabled ? "Estado.Conectando" : "Estado.Parado") : tip);
			status_box->addWidget(l);
		}
	}

	void refresh_header()
	{
		bool p = A->paused();
		pause_btn->blockSignals(true);
		pause_btn->setChecked(p);
		pause_btn->blockSignals(false);
		pause_btn->setText(p ? T("Panel.Reanudar") : T("Panel.Pausar"));
		pause_btn->setToolTip(T("Panel.PausarAyuda"));
		int n = A->source_count();
		src_info->setText(n > 0 ? QString(T("Panel.FuentesEnEscena")).arg(n) : T("Panel.SinFuente"));
	}

	void refresh_activity()
	{
		auto *st = Store::get();
		int per[TC_PLATFORM_COUNT] = {0};
		for (auto &r : st->recent)
			if (r.second >= 0 && r.second < TC_PLATFORM_COUNT)
				per[r.second]++;
		QString rate;
		for (int i = 0; i < TC_PLATFORM_COUNT; i++)
			rate += QString("%1 <b>%2</b> %3<br>").arg(chip_html(i)).arg(per[i]).arg(T("Panel.PorMinuto"));
		act_rate->setText(rate);
		std::vector<std::pair<int, QString>> top;
		for (auto &c : st->chatters)
			top.push_back({c.second, c.first});
		std::sort(top.begin(), top.end(), [](auto &a, auto &b) { return a.first > b.first; });
		QString t;
		for (size_t i = 0; i < top.size() && i < 8; i++) {
			int p = top[i].second.section('|', 0, 0).toInt();
			t += QString("%1 %2 <span style=\"color:#7d8896;\">%3</span><br>")
				     .arg(chip_html(p), esc(top[i].second.section('|', 1)))
				     .arg(top[i].first);
		}
		act_top->setText(t);
		QString e;
		int k = 0;
		for (auto it = st->msgs.rbegin(); it != st->msgs.rend() && k < 8; ++it) {
			const tc_ui_msg &m = (*it)->m;
			if (m.kind == TC_EV_CHAT || (m.flags & TC_F_TEST))
				continue;
			e += QString("%1 <b>%2</b> %3<br>").arg(chip_html(m.platform), esc(u8(m.user)), esc(u8(m.text)).left(80));
			k++;
		}
		act_events->setText(e.isEmpty() ? T("Panel.SinEventos") : e);
	}

	void select_data(QComboBox *cb, const char *v)
	{
		int i = cb->findData(u8(v));
		cb->setCurrentIndex(i >= 0 ? i : 0);
	}

public:
	void load_config()
	{
		loading = true;
		tc_config c;
		A->get_config(&c);
		select_data(style_cb, c.style);
		select_data(bg_cb, c.background);
		select_data(side_style, c.style);
		select_data(side_bg, c.background);
		size_sb->setValue(c.font_px);
		max_sb->setValue(c.max_msgs);
		events_cb->setChecked(c.show_events);
		voice_btn->setChecked(c.voice_on);
		voice_btn->setText(c.voice_on ? "● " + T("Panel.VozActiva") : T("Panel.VozApagada"));
		voice_btn->setStyleSheet(c.voice_on ? "QPushButton{color:#cf4655;}" : "");
		voice_on->setChecked(c.voice_on);
		side_voice->setChecked(c.voice_on);
		if (auto *b = voice_mode->button(c.voice_mode))
			b->setChecked(true);
		if (auto *b = side_mode->button(c.voice_mode))
			b->setChecked(true);
		voice_rate->setValue(c.voice_rate);
		voice_vol->setValue(c.voice_volume);
		voice_names->setChecked(c.voice_names);
		{
			int vi = c.voice[0] ? voice_name->findText(u8(c.voice)) : 0;
			if (vi < 0) {
				voice_name->addItem(u8(c.voice));
				vi = voice_name->count() - 1;
			}
			voice_name->setCurrentIndex(vi);
		}
		f_cmd->setChecked(c.hide_commands);
		f_bots->setChecked(c.hide_bots);
		f_links->setChecked(c.hide_links);
		if (!f_words->hasFocus())
			f_words->setPlainText(u8(c.blocked_words));
		if (!f_users->hasFocus())
			f_users->setPlainText(u8(c.blocked_users));
		for (int i = 0; i < TC_PLATFORM_COUNT; i++)
			show_net[i]->setChecked(c.show_platform[i]);
		/* filas de canales: solo si cambian (no pisar lo que se escribe) */
		bool same = (int)ch.size() == c.num_ch;
		for (int i = 0; same && i < c.num_ch; i++)
			same = ch[i].net->currentIndex() == c.ch[i].platform && ch[i].name->text() == u8(c.ch[i].channel) &&
			       ch[i].key->text() == u8(c.ch[i].key) && ch[i].on->isChecked() == c.ch[i].enabled;
		if (!same) {
			for (auto &r : ch)
				delete r.w;
			ch.clear();
			for (int i = 0; i < c.num_ch; i++)
				add_row(c.ch[i].platform, u8(c.ch[i].channel), c.ch[i].enabled, u8(c.ch[i].key));
			if (c.num_ch == 0)
				add_row(TC_TWITCH, "", true);
		}
		update_preview(c);
		loading = false;
	}

	/* Vista previa con el mismo dibujo que la fuente en escena */
	void update_preview(const tc_config &c)
	{
		sync_look(); /* el chat con «Diseno de escena» sigue al estilo elegido */
		const int W = 440, H = 520;
		QImage img(W, H, QImage::Format_RGBA8888_Premultiplied);
		QPainter p(&img);
		QLinearGradient g(0, 0, 0, H);
		g.setColorAt(0, QColor("#1b2638"));
		g.setColorAt(1, QColor("#3a4256"));
		p.fillRect(img.rect(), g);
		struct sample {
			int plat, kind;
			uint32_t flags;
			const char *user, *text, *amount, *label;
		};
		/* textos de muestra en el idioma de OBS */
		QByteArray m1 = T("Muestra.1").toUtf8(), m2 = T("Muestra.2").toUtf8(), m3 = T("Muestra.3").toUtf8(),
			   m4 = T("Muestra.4").toUtf8(), m5 = T("Muestra.5").toUtf8(), mc = T("Muestra.Cantidad").toUtf8();
		const sample ss[] = {
			{TC_TIKTOK, TC_EV_CHAT, 0, "mario.rush", m1.constData(), nullptr, nullptr},
			{TC_YOUTUBE, TC_EV_CHAT, TC_F_MOD, "Clara Vega", m2.constData(), nullptr, nullptr},
			{TC_TWITCH, TC_EV_CHAT, TC_F_SUB, "PixelPanda", m3.constData(), nullptr, nullptr},
			{TC_KICK, TC_EV_NOTICE, 0, "Toni_RS", m4.constData(), nullptr, "Etiqueta.Aviso"},
			{TC_TWITCH, TC_EV_PAID, 0, "LunaPixel", m5.constData(), mc.constData(), "Etiqueta.Apoyo"},
		};
		const double scale = 0.85;
		tc_raster_style rs = {};
		QByteArray sid = QByteArray(c.style), bid = QByteArray(c.background);
		rs.id = sid.constData();
		rs.background = bid.constData();
		rs.width = W - 24; /* la tarjeta nunca se sale de la vista previa */
		rs.font_px = int(c.font_px * scale);
		rs.pad_x = int(11 * c.font_px / 17 * scale);
		rs.pad_y = int(7 * c.font_px / 17 * scale);
		rs.radius = 6;
		rs.bg = 0xE011161D;
		rs.text = 0xFFE6EBF0;
		rs.font_body = "Inter";
		rs.font_label = "Oswald";
		std::vector<QImage> cards;
		for (const sample &x : ss) {
			QByteArray lab = x.label ? T(x.label).toUtf8() : QByteArray();
			tc_raster_in in = {};
			in.platform = x.plat;
			in.kind = x.kind;
			in.flags = x.flags;
			in.user = x.user;
			in.text = x.text;
			in.amount = x.amount;
			in.label = x.label ? lab.constData() : nullptr;
			in.label_color = x.kind == TC_EV_PAID ? 0xFFE9B949 : 0xFF3E8FD6;
			in.style = &rs;
			tc_raster_out out = {};
			if (tc_raster_card(TC_RASTER_ABI, &in, &out) && out.rgba)
				cards.push_back(QImage(out.rgba, out.width, out.height, out.stride,
						       QImage::Format_RGBA8888_Premultiplied)
							.copy());
			tc_raster_free(&out);
		}
		int y = H - 12;
		for (int i = (int)cards.size() - 1; i >= 0 && y > 0; i--) {
			y -= cards[i].height();
			p.drawImage(12, y, cards[i]);
			y -= int(6 * c.font_px / 17 * scale);
		}
		p.end();
		style_preview->setPixmap(QPixmap::fromImage(img));
	}

protected:
	void resizeEvent(QResizeEvent *e) override
	{
		QWidget::resizeEvent(e);
		bool big = width() >= 1600;
		if (big != activity->isVisible()) {
			activity->setVisible(big);
			if (big)
				refresh_activity();
		}
	}
	void showEvent(QShowEvent *e) override
	{
		QWidget::showEvent(e);
		refresh_header();
	}
};

QPointer<PanelWindow> g_window;

/* ------------------------------------------------------------ panel acoplable */

class Dock : public QWidget {
public:
	Dock()
	{
		setObjectName("tcdock");
		setStyleSheet(kSheet);
		auto *v = new QVBoxLayout(this);
		v->setContentsMargins(8, 8, 8, 8);
		v->setSpacing(6);
		auto *head = new QHBoxLayout();
		head->addWidget(new QLabel("<span style=\"color:#e6ebf0;font-weight:800;letter-spacing:1px;\">TOTALCHA</span>"
					   "<span style=\"color:#3e8fd6;font-weight:800;letter-spacing:1px;\">TRON</span>"));
		dots = new QLabel();
		head->addWidget(dots);
		head->addStretch(1);
		auto *open = new QPushButton("⤢");
		open->setToolTip(T("Dock.AbrirVentana"));
		open->setFixedWidth(36);
		pause = new QPushButton("❚❚");
		pause->setCheckable(true);
		pause->setToolTip(T("Panel.PausarAyuda"));
		pause->setFixedWidth(40);
		head->addWidget(open);
		head->addWidget(float_button(true));
		head->addWidget(pause);
		v->addLayout(head);
		auto *filters = new FilterBar(false);
		v->addWidget(filters);
		list = new ChatList(SLOT_DOCK, true, nullptr);
		list->on_zoom = [](int d) { change_font(false, d); };
		v->addWidget(list, 1);
		auto *foot = new QHBoxLayout();
		voice = new QCheckBox(T("Pestana.Voz"));
		foot->addWidget(voice);
		auto *scene = scene_button();
		scene->setText(T("Flotante.Escena"));
		foot->addWidget(scene);
		foot->addStretch(1);
		foot->addWidget(font_buttons(false));
		auto *end = new QPushButton("↓");
		end->setToolTip(T("Panel.IrAlFinal"));
		end->setFixedWidth(36);
		foot->addWidget(end);
		v->addLayout(foot);

		filters->changed = [this](int f, bool ev) {
			list->model.filter = f;
			list->model.only_events = ev;
			list->refilter();
		};
		connect(open, &QPushButton::clicked, this, []() { tc_panel_show(TC_UI_ABI, A); });
		connect(pause, &QPushButton::toggled, this, [](bool on) { A->set_paused(on); });
		connect(end, &QPushButton::clicked, this, [this]() {
			list->scrollToBottom();
			list->follow = true;
		});
		connect(voice, &QCheckBox::toggled, this, [this](bool on) {
			if (loading)
				return;
			tc_config c;
			A->get_config(&c);
			c.voice_on = on;
			A->set_config(&c);
		});
		Store::get()->on_status.add(this, [this]() { refresh(); });
		refresh();
	}

private:
	QLabel *dots;
	QPushButton *pause;
	QCheckBox *voice;
	ChatList *list;
	bool loading = false;
	void refresh()
	{
		QString d;
		for (auto &s : Store::get()->status)
			d += QString("<span style=\"color:%1;\">●</span>").arg(status_color(s.status, s.enabled));
		dots->setText(d);
		loading = true;
		tc_config c;
		A->get_config(&c);
		voice->setChecked(c.voice_on);
		pause->blockSignals(true);
		pause->setChecked(A->paused());
		pause->blockSignals(false);
		loading = false;
	}
};

} // namespace

extern "C" TC_PANEL_API int tc_panel_show(int abi, const struct tc_core_api *api)
{
	if (abi != TC_UI_ABI || !api || api->abi != TC_UI_ABI || !qApp)
		return 0;
	A = api;
	if (!g_window) {
		g_window = new PanelWindow();
	}
	g_window->load_config();
	g_window->show();
	if (g_window->isMinimized())
		g_window->showNormal();
	g_window->raise();
	g_window->activateWindow();
	return 1;
}

extern "C" TC_PANEL_API void *tc_dock_create(int abi, const struct tc_core_api *api)
{
	if (abi != TC_UI_ABI || !api || api->abi != TC_UI_ABI || !qApp)
		return nullptr;
	A = api;
	auto *d = new Dock();
	/* el chat flotante quedo abierto al cerrar OBS: se vuelve a abrir */
	tc_config c;
	A->get_config(&c);
	if (c.float_open || getenv("TOTALCHATRON_FLOTANTE"))
		QTimer::singleShot(1200, qApp, []() {
			if (!Store::stopped) {
				float_window()->open();
				g_float_changed();
			}
		});
	return d;
}

extern "C" TC_PANEL_API int tc_panel_state(char *geom, size_t n)
{
	if (geom && n)
		geom[0] = 0;
	if (!g_window)
		return 0;
	/* minimizada tambien cuenta como abierta */
	bool open = g_window->isVisible();
	if (open && geom && n) {
		QByteArray b = g_window->saveGeometry().toBase64();
		if ((size_t)b.size() < n)
			memcpy(geom, b.constData(), (size_t)b.size() + 1);
	}
	return open ? 1 : 0;
}

extern "C" TC_PANEL_API int tc_panel_restore(int abi, const struct tc_core_api *api, const char *geom)
{
	if (abi != TC_UI_ABI || !api || api->abi != TC_UI_ABI || !qApp)
		return 0;
	A = api;
	if (!g_window) {
		g_window = new PanelWindow();
		if (geom && *geom) {
			/* restoreGeometry ya la saca de una pantalla que no este */
			g_window->restoreGeometry(QByteArray::fromBase64(QByteArray(geom)));
		}
	}
	return tc_panel_show(abi, api);
}

extern "C" TC_PANEL_API void tc_panel_close(void)
{
	if (g_float) {
		/* se guarda abierto o cerrado para la proxima vez */
		g_float->save(g_float->isVisible());
		g_float->hide();
		delete g_float.data();
	}
	Store::get()->stop();
	if (g_prompter) {
		g_prompter->hide();
		delete g_prompter.data();
	}
	if (g_window) {
		g_window->hide();
		delete g_window.data();
	}
}
