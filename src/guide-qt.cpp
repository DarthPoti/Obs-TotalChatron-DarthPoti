/*
 * TotalChatron by DarthPoti - ventana de la guia (Qt)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Una sola ventana con imagen, titulo y texto de cada paso, y botones
 * Atras / Siguiente / Cerrar. Sin Q_OBJECT (no hace falta moc).
 */
#include "guide-qt.h"

#include <QDialog>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QAction>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <QWidget>
#include <vector>

namespace {

const int IMG_W = 560;
const int IMG_H = 260;

struct Page {
	QString chip, title, text, image;
};

QString to_html(const QString &plain)
{
	QString h = plain.toHtmlEscaped();
	/* enlaces: https://... o github.com/... */
	static const QRegularExpression url(
		QStringLiteral("((?:https?://|github\\.com/)[A-Za-z0-9._~/%#?=&+-]+[A-Za-z0-9/])"));
	QString out;
	int last = 0;
	auto it = url.globalMatch(h);
	while (it.hasNext()) {
		auto m = it.next();
		QString u = m.captured(1);
		QString href = u.startsWith(QStringLiteral("http")) ? u : QStringLiteral("https://") + u;
		out += h.mid(last, m.capturedStart(1) - last);
		out += QStringLiteral("<a href=\"%1\">%2</a>").arg(href, u);
		last = m.capturedEnd(1);
	}
	out += h.mid(last);
	out.replace(QStringLiteral("\n"), QStringLiteral("<br>"));
	return out;
}

class GuideDialog : public QDialog {
public:
	GuideDialog(QWidget *parent, const ct_guide_labels *l, std::vector<Page> pages, int start)
		: QDialog(parent),
		  pages_(std::move(pages))
	{
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(QString::fromUtf8(l->window_title));
		setWindowFlag(Qt::WindowContextHelpButtonHint, false);
		doneText_ = QString::fromUtf8(l->done);
		nextText_ = QString::fromUtf8(l->next);

		auto *root = new QVBoxLayout(this);
		root->setContentsMargins(20, 20, 20, 16);
		root->setSpacing(10);

		image_ = new QLabel(this);
		image_->setFixedSize(IMG_W, IMG_H);
		image_->setAlignment(Qt::AlignCenter);
		image_->setStyleSheet(QStringLiteral("QLabel{background:#11161d;border-radius:8px;}"));
		root->addWidget(image_, 0, Qt::AlignHCenter);

		chip_ = new QLabel(this);
		chip_->setStyleSheet(QStringLiteral("QLabel{color:#e05a68;font-weight:bold;letter-spacing:1px;}"));
		root->addWidget(chip_);

		title_ = new QLabel(this);
		QFont tf = title_->font();
		tf.setPointSizeF(tf.pointSizeF() * 1.45);
		tf.setBold(true);
		title_->setFont(tf);
		title_->setWordWrap(true);
		root->addWidget(title_);

		text_ = new QLabel(this);
		text_->setWordWrap(true);
		text_->setTextFormat(Qt::RichText);
		text_->setOpenExternalLinks(true);
		text_->setTextInteractionFlags(Qt::TextBrowserInteraction);
		text_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
		text_->setFixedWidth(IMG_W);
		text_->setMinimumHeight(150);
		root->addWidget(text_, 1);

		dots_ = new QLabel(this);
		dots_->setAlignment(Qt::AlignCenter);
		dots_->setTextFormat(Qt::RichText);
		root->addWidget(dots_);

		auto *row = new QHBoxLayout();
		auto *footer = new QLabel(QString::fromUtf8(l->footer), this);
		footer->setStyleSheet(QStringLiteral("QLabel{color:#7d8896;}"));
		close_ = new QPushButton(QString::fromUtf8(l->close), this);
		prev_ = new QPushButton(QStringLiteral("← ") + QString::fromUtf8(l->prev), this);
		next_ = new QPushButton(this);
		next_->setDefault(true);
		next_->setAutoDefault(true);
		prev_->setAutoDefault(false);
		close_->setAutoDefault(false);
		row->addWidget(footer);
		row->addStretch(1);
		row->addWidget(close_);
		row->addSpacing(12);
		row->addWidget(prev_);
		row->addWidget(next_);
		root->addLayout(row);

		connect(close_, &QPushButton::clicked, this, &QDialog::close);
		connect(prev_, &QPushButton::clicked, this, [this]() { go(cur_ - 1); });
		connect(next_, &QPushButton::clicked, this, [this]() {
			if (cur_ + 1 >= (int)pages_.size())
				close();
			else
				go(cur_ + 1);
		});

		go(start);
		adjustSize();
		setFixedSize(sizeHint());
	}

	void go(int i)
	{
		if (pages_.empty())
			return;
		if (i < 0)
			i = 0;
		if (i >= (int)pages_.size())
			i = (int)pages_.size() - 1;
		cur_ = i;
		const Page &p = pages_[i];

		QPixmap px;
		if (!p.image.isEmpty() && px.load(p.image)) {
			qreal dpr = devicePixelRatioF();
			px = px.scaled(QSize(IMG_W, IMG_H) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
			px.setDevicePixelRatio(dpr);
			image_->setPixmap(px);
			image_->show();
		} else {
			image_->clear();
		}
		chip_->setText(p.chip.toUpper());
		chip_->setVisible(!p.chip.isEmpty());
		title_->setText(p.title);
		text_->setText(to_html(p.text));

		QString d;
		for (int k = 0; k < (int)pages_.size(); k++)
			d += k == i ? QStringLiteral("<span style=\"color:#e05a68;font-size:16px;\">●</span> ")
				    : QStringLiteral("<span style=\"color:#4a5563;font-size:16px;\">●</span> ");
		dots_->setText(d.trimmed());

		bool last = i + 1 >= (int)pages_.size();
		prev_->setEnabled(i > 0);
		next_->setText(last ? doneText_ : nextText_ + QStringLiteral(" →"));
		close_->setVisible(!last);
		next_->setFocus();
	}

protected:
	void keyPressEvent(QKeyEvent *e) override
	{
		if (e->key() == Qt::Key_Left && cur_ > 0) {
			go(cur_ - 1);
			return;
		}
		if (e->key() == Qt::Key_Right && cur_ + 1 < (int)pages_.size()) {
			go(cur_ + 1);
			return;
		}
		QDialog::keyPressEvent(e);
	}

private:
	std::vector<Page> pages_;
	int cur_ = 0;
	QString doneText_, nextText_;
	QLabel *image_, *chip_, *title_, *text_, *dots_;
	QPushButton *close_, *prev_, *next_;
};

QPointer<GuideDialog> g_dialog;

QString u8(const char *s)
{
	return s ? QString::fromUtf8(s) : QString();
}

} // namespace

extern "C" int ct_guide_qt_show(int abi, void *parent, const struct ct_guide_labels *labels,
				const struct ct_guide_page *pages, int count, int start)
{
	if (abi != CT_GUIDE_ABI || !labels || !pages || count <= 0)
		return 0;
	if (g_dialog) {
		g_dialog->go(start);
		g_dialog->raise();
		g_dialog->activateWindow();
		return 1;
	}
	std::vector<Page> v;
	v.reserve((size_t)count);
	for (int i = 0; i < count; i++)
		v.push_back({u8(pages[i].chip), u8(pages[i].title), u8(pages[i].text), u8(pages[i].image)});
	g_dialog = new GuideDialog(static_cast<QWidget *>(parent), labels, std::move(v), start);
	g_dialog->show();
	g_dialog->raise();
	g_dialog->activateWindow();
	return 1;
}

namespace {

QMenu *find_tools_menu(QWidget *mw)
{
	/* OBS llama "menuTools" al menu Herramientas */
	if (QMenu *m = mw->findChild<QMenu *>(QStringLiteral("menuTools")))
		return m;
	return nullptr;
}

} // namespace

extern "C" void *ct_codepoti_menu_add(int abi, void *main_window, const char *plugin_id,
				      const char *plugin_title, const char *text, int checked,
				      ct_menu_cb cb, void *data)
{
	(void)plugin_id;
	if (abi != CT_GUIDE_ABI || !main_window || !plugin_title || !text || !cb)
		return nullptr;
	QWidget *mw = static_cast<QWidget *>(main_window);
	QMenu *tools = find_tools_menu(mw);
	if (!tools)
		return nullptr;
	QMenu *root = tools->findChild<QMenu *>(QStringLiteral("CodePotiMenu"), Qt::FindDirectChildrenOnly);
	if (!root) {
		/* al principio de Herramientas, con un separador debajo */
		root = new QMenu(QStringLiteral("CodePoti"), tools);
		root->setObjectName(QStringLiteral("CodePotiMenu"));
		QAction *first = tools->actions().isEmpty() ? nullptr : tools->actions().first();
		tools->insertMenu(first, root);
		if (first)
			tools->insertSeparator(first);
	}
	QString sub_name = QStringLiteral("CodePoti.") + u8(plugin_title);
	QMenu *sub = root->findChild<QMenu *>(sub_name, Qt::FindDirectChildrenOnly);
	if (!sub) {
		sub = new QMenu(u8(plugin_title), root);
		sub->setObjectName(sub_name);
		/* en orden alfabetico, para que salgan igual los cargue quien los cargue */
		QAction *before = nullptr;
		for (QAction *a : root->actions()) {
			if (a->menu() && a->text().compare(sub->title(), Qt::CaseInsensitive) > 0) {
				before = a;
				break;
			}
		}
		root->insertMenu(before, sub);
	}
	QAction *act = sub->addAction(u8(text));
	if (checked >= 0) {
		act->setCheckable(true);
		act->setChecked(checked != 0);
	}
	QObject::connect(act, &QAction::triggered, act, [cb, data]() { cb(data); });
	return act;
}

extern "C" void ct_codepoti_menu_check(void *action, int checked)
{
	if (action)
		static_cast<QAction *>(action)->setChecked(checked != 0);
}

/* Al cerrar OBS: quita el submenu de este plugin (y CodePoti si se queda
 * vacio), para que ninguna opcion apunte a un plugin ya descargado. */
extern "C" void ct_codepoti_menu_remove(int abi, void *main_window, const char *plugin_title)
{
	if (abi != CT_GUIDE_ABI || !main_window || !plugin_title)
		return;
	QMenu *tools = find_tools_menu(static_cast<QWidget *>(main_window));
	if (!tools)
		return;
	QMenu *root = tools->findChild<QMenu *>(QStringLiteral("CodePotiMenu"), Qt::FindDirectChildrenOnly);
	if (!root)
		return;
	QMenu *sub = root->findChild<QMenu *>(QStringLiteral("CodePoti.") + u8(plugin_title),
					      Qt::FindDirectChildrenOnly);
	if (sub) {
		root->removeAction(sub->menuAction());
		delete sub;
	}
	bool empty = true;
	for (QAction *a : root->actions())
		if (!a->isSeparator())
			empty = false;
	if (empty) {
		QList<QAction *> acts = tools->actions();
		int idx = acts.indexOf(root->menuAction());
		tools->removeAction(root->menuAction());
		if (idx >= 0 && idx + 1 < acts.size() && acts[idx + 1]->isSeparator())
			tools->removeAction(acts[idx + 1]);
		delete root;
	}
}
