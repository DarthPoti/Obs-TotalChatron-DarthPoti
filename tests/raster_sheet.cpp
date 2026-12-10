/* TotalChatron by DarthPoti - hoja de prueba de estilos y fondos
 * Dibuja los mismos mensajes con cada estilo (y cada fondo con Tactico)
 * para compararlos con las capturas de Patricia.
 * uso: raster_sheet data/fonts salida/ */
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QLinearGradient>
#include <QDir>
#include <cstdio>
#include <vector>
#include "../src/chat.h"
#include "../src/raster-api.h"

struct sample {
	int plat, kind;
	uint32_t flags;
	const char *user, *text, *amount, *label;
	uint32_t lc;
};

static const sample ss[] = {
	{TC_TIKTOK, TC_EV_CHAT, 0, "mario.rush", "jajajaja el salto ese", nullptr, nullptr, 0},
	{TC_YOUTUBE, TC_EV_CHAT, TC_F_MOD, "Clara Vega", "el enlace del Discord está en la descripción", nullptr, nullptr, 0},
	{TC_TWITCH, TC_EV_CHAT, TC_F_SUB, "PixelPanda", "¿cuántas victorias llevamos hoy?", nullptr, nullptr, 0},
	{TC_KICK, TC_EV_NOTICE, TC_F_SUB, "Toni_RS", "primera vez por aquí y me quedo", nullptr, "Suscripción nueva", 0xFF3E8FD6},
	{TC_TIKTOK, TC_EV_CHAT, TC_F_VIP, "lucia.plays", "saludos desde Valencia", nullptr, nullptr, 0},
	{TC_TWITCH, TC_EV_PAID, 0, "Grillo77", "esa estrategia es de manual, bien jugado", "500 bits", "Apoyo · 500 bits", 0xFFE9B949},
};

static QImage column(const char *style, const char *bg, int w, int h, int font)
{
	QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
	QPainter p(&img);
	QLinearGradient g(0, 0, 0, h);
	g.setColorAt(0, QColor("#141c2b"));
	g.setColorAt(1, QColor("#323b52"));
	p.fillRect(img.rect(), g);
	tc_raster_style rs = {};
	rs.id = style;
	rs.background = bg;
	rs.width = w - 28;
	rs.font_px = font;
	rs.pad_x = 11;
	rs.pad_y = 7;
	rs.radius = 6;
	rs.bg = 0xE011161D;
	rs.text = 0xFFE6EBF0;
	int y = h - 14;
	for (int i = (int)(sizeof(ss) / sizeof(ss[0])) - 1; i >= 0 && y > 0; i--) {
		const sample &x = ss[i];
		tc_raster_emote_in em = {12, 4};
		tc_raster_in in = {};
		in.platform = x.plat;
		in.kind = x.kind;
		in.flags = x.flags;
		in.user = x.user;
		in.text = x.text;
		in.amount = x.amount;
		in.time = "22:51";
		in.label = x.label;
		in.label_color = x.lc;
		in.style = &rs;
		if (i == 0) {
			in.emotes = &em;
			in.num_emotes = 1;
		}
		tc_raster_out out = {};
		if (!tc_raster_card(TC_RASTER_ABI, &in, &out))
			continue;
		QImage c(out.rgba, out.width, out.height, out.stride, QImage::Format_RGBA8888_Premultiplied);
		y -= out.height;
		p.drawImage(14, y, c);
		for (int k = 0; k < out.num_emotes; k++) /* emote: cuadro azul */
			p.fillRect(QRectF(14 + out.emotes[k].x, y + out.emotes[k].y, out.emotes[k].w, out.emotes[k].h),
				   QColor(62, 143, 214, 160));
		y -= 6 * font / 17;
		tc_raster_free(&out);
	}
	p.setPen(Qt::white);
	p.drawText(10, 18, QString("%1 + %2").arg(style, bg));
	return img;
}

int main(int argc, char **argv)
{
	qputenv("QT_QPA_PLATFORM", "offscreen");
	QGuiApplication app(argc, argv);
	if (argc < 3)
		return 1;
	printf("letras: %d\n", tc_raster_load_fonts(TC_RASTER_ABI, argv[1]));
	const char *styles[][2] = {{"tactico", "placa"}, {"neon", "sin"}, {"capsulas", "capsula"}, {"rafaga", "sin"},
				   {"visor", "placa"}, {"columna", "placa"}, {"teletipo", "placa"}, {"terminal", "ventana"},
				   {"holo", "holo"}, {"vanguardia", "esquirla"}, {"escuadra", "parte"}};
	const char *bgs[] = {"placa", "vidrio", "capsula", "ventana", "sin", "filo", "horizonte", "malecon", "metropolis",
			     "circuito", "arcade", "interferencia", "corchetes", "rejilla", "holo", "carbono", "esquirla", "parte"};
	QString dir = QString::fromUtf8(argv[2]);
	QDir().mkpath(dir);
	for (auto &st : styles)
		column(st[0], st[1], 560, 720, 17).save(dir + QString("/estilo-%1.png").arg(st[0]));
	for (const char *b : bgs)
		column("tactico", b, 560, 720, 17).save(dir + QString("/fondo-%1.png").arg(b));
	/* hoja: 6 columnas */
	const int n1 = 11, n2 = 18, cw = 560, ch = 720;
	QImage sheet(cw * 6, ch * ((n1 + 5) / 6 + (n2 + 5) / 6), QImage::Format_RGB32);
	sheet.fill(Qt::black);
	QPainter p(&sheet);
	int i = 0;
	for (auto &st : styles) {
		p.drawImage((i % 6) * cw, (i / 6) * ch, QImage(dir + QString("/estilo-%1.png").arg(st[0])));
		i++;
	}
	i = 12;
	for (const char *b : bgs) {
		p.drawImage((i % 6) * cw, (i / 6) * ch, QImage(dir + QString("/fondo-%1.png").arg(b)));
		i++;
	}
	p.end();
	sheet.scaled(sheet.width() / 2, sheet.height() / 2, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(dir + "/hoja.png");
	return 0;
}
