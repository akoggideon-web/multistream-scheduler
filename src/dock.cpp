// Multistream Scheduler for OBS — the control dock.
#include "dock.hpp"
#include "destination-dialog.hpp"
#include "destinations.hpp"
#include "event-dialog.hpp"
#include "scheduler.hpp"
#include "ui-util.hpp"

#include <obs-frontend-api.h>

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace ms {

namespace {

const char *dotColor(LinkState s)
{
	switch (s) {
	case LinkState::Live:
		return "#2ecc71";
	case LinkState::Starting:
	case LinkState::Reconnecting:
	case LinkState::Stopping:
		return "#f1c40f";
	case LinkState::Error:
		return "#e74c3c";
	default:
		return "#7f8c8d";
	}
}

QString timeText(const QDateTime &t)
{
	QLocale loc;
	if (t.date() == QDate::currentDate())
		return loc.toString(t.time(), QLocale::ShortFormat);
	return loc.toString(t, QStringLiteral("ddd d MMM, ")) + loc.toString(t.time(), QLocale::ShortFormat);
}

} // namespace

// ---------------------------------------------------------------------------
// DestinationRow

DestinationRow::DestinationRow(const QString &id, QWidget *parent) : QFrame(parent), id_(id)
{
	setFrameShape(QFrame::StyledPanel);
	auto *lay = new QHBoxLayout(this);
	lay->setContentsMargins(6, 4, 6, 4);

	enabled_ = new QCheckBox(this);
	enabled_->setToolTip(QStringLiteral("Include in \"Go live on all\" and follow-the-OBS-stream"));
	connect(enabled_, &QCheckBox::toggled, this, [this](bool on) {
		if (const Destination *d = Multistream::instance().find(id_)) {
			if (d->enabled == on)
				return;
			Destination copy = *d;
			copy.enabled = on;
			Multistream::instance().upsert(copy);
		}
	});
	lay->addWidget(enabled_);

	dot_ = new QLabel(QStringLiteral("●"), this);
	lay->addWidget(dot_);

	auto *text = new QVBoxLayout();
	text->setSpacing(0);
	name_ = new QLabel(this);
	name_->setStyleSheet(QStringLiteral("font-weight: bold;"));
	detail_ = new QLabel(this);
	makeMuted(detail_, true);
	detail_->setWordWrap(true);
	name_->setWordWrap(true);
	status_ = new QLabel(this);
	status_->setWordWrap(true);
	text->addWidget(name_);
	text->addWidget(detail_);
	text->addWidget(status_);
	lay->addLayout(text, 1);

	go_ = new QPushButton(this);
	go_->setMinimumWidth(70);
	connect(go_, &QPushButton::clicked, this, [this]() {
		auto &m = Multistream::instance();
		LinkState s = m.status(id_).state;
		if (s == LinkState::Offline || s == LinkState::Error) {
			QString err = m.start(id_);
			if (!err.isEmpty())
				QMessageBox::information(this, QStringLiteral("Multistream"), err);
		} else {
			m.stop(id_);
		}
	});
	lay->addWidget(go_);

	more_ = new QToolButton(this);
	more_->setText(QStringLiteral("⋯"));
	more_->setPopupMode(QToolButton::InstantPopup);
	auto *menu = new QMenu(more_);
	menu->addAction(QStringLiteral("Edit…"), this, [this]() {
		const Destination *d = Multistream::instance().find(id_);
		if (!d)
			return;
		DestinationDialog dlg(*d, window());
		if (dlg.exec() == QDialog::Accepted)
			Multistream::instance().upsert(dlg.result());
	});
	menu->addAction(QStringLiteral("Move up"), this, [this]() { Multistream::instance().move(id_, -1); });
	menu->addAction(QStringLiteral("Move down"), this, [this]() { Multistream::instance().move(id_, 1); });
	menu->addSeparator();
	menu->addAction(QStringLiteral("Delete"), this, [this]() {
		const Destination *d = Multistream::instance().find(id_);
		if (!d)
			return;
		if (QMessageBox::question(window(), QStringLiteral("Delete destination"),
					  QStringLiteral("Delete \"%1\"?").arg(d->name)) == QMessageBox::Yes)
			Multistream::instance().remove(id_);
	});
	more_->setMenu(menu);
	lay->addWidget(more_);

	refresh();
}

void DestinationRow::refresh()
{
	const Destination *d = Multistream::instance().find(id_);
	if (!d)
		return;
	LinkStatus st = Multistream::instance().status(id_);

	QSignalBlocker block(enabled_);
	enabled_->setChecked(d->enabled);
	name_->setText(d->name);

	QStringList bits;
	if (const PlatformPreset *p = findPreset(d->platform))
		bits << QString::fromUtf8(p->label);
	bits << (d->ownEncoder ? QStringLiteral("own encoder %1 Kbps").arg(d->videoBitrate)
			       : QStringLiteral("shares OBS encoder"));
	if (d->followMain)
		bits << QStringLiteral("follows OBS stream");
	detail_->setText(bits.join(QStringLiteral(" · ")));

	dot_->setStyleSheet(QStringLiteral("color: %1; font-size: 16px;").arg(QLatin1String(dotColor(st.state))));
	status_->setText(stateText(st));
	status_->setStyleSheet(st.state == LinkState::Error ? QStringLiteral("color: #e74c3c;") : QString());

	bool running = st.state == LinkState::Starting || st.state == LinkState::Live ||
		       st.state == LinkState::Reconnecting || st.state == LinkState::Stopping;
	go_->setText(running ? QStringLiteral("Stop") : QStringLiteral("Go live"));
	go_->setEnabled(st.state != LinkState::Stopping);
	setEnabled(true);
	name_->setEnabled(d->enabled);
}

// ---------------------------------------------------------------------------
// SchedulerDock

SchedulerDock::SchedulerDock(QWidget *parent) : QWidget(parent)
{
	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(4, 4, 4, 4);

	auto *header = new QHBoxLayout();
	mainStatus_ = new QLabel(this);
	nextLabel_ = new QLabel(this);
	nextLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	nextLabel_->setWordWrap(true);
	header->addWidget(mainStatus_);
	header->addWidget(nextLabel_, 1);
	root->addLayout(header);

	banner_ = new QFrame(this);
	banner_->setFrameShape(QFrame::StyledPanel);
	auto *bl = new QHBoxLayout(banner_);
	bl->setContentsMargins(6, 4, 6, 4);
	bannerText_ = new QLabel(banner_);
	bannerText_->setWordWrap(true);
	bannerA_ = new QPushButton(banner_);
	bannerB_ = new QPushButton(banner_);
	bl->addWidget(bannerText_, 1);
	bl->addWidget(bannerA_);
	bl->addWidget(bannerB_);
	banner_->hide();
	root->addWidget(banner_);

	auto *tabs = new QTabWidget(this);
	tabs->addTab(buildDestinationsTab(), QStringLiteral("Destinations"));
	tabs->addTab(buildScheduleTab(), QStringLiteral("Schedule"));
	root->addWidget(tabs, 1);

	auto &m = Multistream::instance();
	connect(&m, &Multistream::listChanged, this, [this]() {
		rebuildDestinations();
		rebuildEvents();
	});
	connect(&m, &Multistream::statusChanged, this, [this](const QString &id) {
		auto it = rows_.find(id);
		if (it != rows_.end())
			it->second->refresh();
	});
	auto &s = Scheduler::instance();
	connect(&s, &Scheduler::eventsChanged, this, &SchedulerDock::rebuildEvents);
	connect(&s, &Scheduler::activeChanged, this, &SchedulerDock::refreshHeader);
	connect(&s, &Scheduler::ticked, this, [this]() {
		Multistream::instance().updateStats();
		// Keep "Next: ..." lines fresh as time passes.
		int minute = QTime::currentTime().minute();
		if (minute != lastMinute_) {
			lastMinute_ = minute;
			rebuildEvents();
		}
		refreshHeader();
	});

	rebuildDestinations();
	rebuildEvents();
	refreshHeader();
}

QWidget *SchedulerDock::buildDestinationsTab()
{
	auto *page = new QWidget(this);
	auto *lay = new QVBoxLayout(page);
	lay->setContentsMargins(0, 4, 0, 0);

	auto *scroll = new QScrollArea(page);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *inner = new QWidget(scroll);
	destList_ = new QVBoxLayout(inner);
	destList_->setContentsMargins(0, 0, 0, 0);
	destEmpty_ =
		new QLabel(QStringLiteral("No destinations yet.\nAdd YouTube, Facebook, Twitch or any RTMP/SRT server "
					  "and they'll go live alongside your main OBS stream."),
			   inner);
	destEmpty_->setWordWrap(true);
	destEmpty_->setAlignment(Qt::AlignCenter);
	destList_->addWidget(destEmpty_);
	destList_->addStretch(1);
	scroll->setWidget(inner);
	lay->addWidget(scroll, 1);

	auto *buttons = new QHBoxLayout();
	auto *add = new QPushButton(QStringLiteral("+ Add"), page);
	auto *all = new QPushButton(QStringLiteral("Go live on all"), page);
	auto *stop = new QPushButton(QStringLiteral("Stop all"), page);
	all->setToolTip(QStringLiteral("Start every ticked destination (shared-encoder ones wait for the OBS stream)"));
	connect(add, &QPushButton::clicked, this, &SchedulerDock::addDestination);
	connect(all, &QPushButton::clicked, this, &SchedulerDock::startAllDestinations);
	connect(stop, &QPushButton::clicked, this, &SchedulerDock::stopAllDestinations);
	buttons->addWidget(add);
	buttons->addStretch(1);
	buttons->addWidget(all);
	buttons->addWidget(stop);
	lay->addLayout(buttons);
	return page;
}

QWidget *SchedulerDock::buildScheduleTab()
{
	auto *page = new QWidget(this);
	auto *lay = new QVBoxLayout(page);
	lay->setContentsMargins(0, 4, 0, 0);

	events_ = new QListWidget(page);
	events_->setWordWrap(true);
	events_->setToolTip(QStringLiteral("Tick to enable. Double-click to edit."));
	connect(events_, &QListWidget::itemDoubleClicked, this, [this]() { editEvent(); });
	connect(events_, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
		if (updatingEvents_)
			return;
		Scheduler::instance().setEnabled(item->data(Qt::UserRole).toString(),
						 item->checkState() == Qt::Checked);
	});
	connect(events_, &QListWidget::currentRowChanged, this, [this]() { refreshHeader(); });
	lay->addWidget(events_, 1);

	auto *note = new QLabel(QStringLiteral("OBS must be open for scheduled streams to start."), page);
	makeMuted(note, true);
	lay->addWidget(note);

	auto *row1 = new QHBoxLayout();
	auto *add = new QPushButton(QStringLiteral("+ Schedule"), page);
	editBtn_ = new QPushButton(QStringLiteral("Edit"), page);
	deleteBtn_ = new QPushButton(QStringLiteral("Delete"), page);
	connect(add, &QPushButton::clicked, this, &SchedulerDock::addEvent);
	connect(editBtn_, &QPushButton::clicked, this, &SchedulerDock::editEvent);
	connect(deleteBtn_, &QPushButton::clicked, this, &SchedulerDock::deleteEvent);
	row1->addWidget(add);
	row1->addWidget(editBtn_);
	row1->addWidget(deleteBtn_);
	row1->addStretch(1);
	lay->addLayout(row1);

	auto *row2 = new QHBoxLayout();
	skipBtn_ = new QPushButton(QStringLiteral("Skip next"), page);
	runBtn_ = new QPushButton(QStringLiteral("Start now"), page);
	skipBtn_->setToolTip(QStringLiteral("Don't run the next occurrence (click again to undo)"));
	runBtn_->setToolTip(QStringLiteral("Run this event right now, as if its time had come"));
	connect(skipBtn_, &QPushButton::clicked, this, [this]() {
		QString id = selectedEventId();
		if (!id.isEmpty())
			Scheduler::instance().toggleSkipNext(id);
	});
	connect(runBtn_, &QPushButton::clicked, this, [this]() {
		QString id = selectedEventId();
		const ScheduledEvent *ev = Scheduler::instance().find(id);
		if (!ev)
			return;
		if (QMessageBox::question(window(), QStringLiteral("Start now"),
					  QStringLiteral("Go live with \"%1\" now?").arg(ev->name)) == QMessageBox::Yes)
			Scheduler::instance().runNow(id);
	});
	row2->addWidget(skipBtn_);
	row2->addWidget(runBtn_);
	row2->addStretch(1);
	lay->addLayout(row2);
	return page;
}

void SchedulerDock::rebuildDestinations()
{
	for (auto &kv : rows_)
		kv.second->deleteLater();
	rows_.clear();
	const auto &dests = Multistream::instance().destinations();
	int pos = 0;
	for (const auto &d : dests) {
		auto *row = new DestinationRow(d.id, destList_->parentWidget());
		destList_->insertWidget(pos++, row);
		rows_[d.id] = row;
	}
	destEmpty_->setVisible(dests.empty());
}

void SchedulerDock::rebuildEvents()
{
	QString keep = selectedEventId();
	updatingEvents_ = true;
	events_->clear();
	QDateTime now = QDateTime::currentDateTime();
	for (const auto &ev : Scheduler::instance().events()) {
		QString text = ev.name + QStringLiteral("\n") + describeRule(ev);
		if (ev.enabled) {
			bool skipped = Scheduler::instance().isNextSkipped(ev);
			auto next = nextOccurrence(ev, now);
			if (skipped && next)
				text += QStringLiteral("\nNext one skipped (%1)").arg(timeText(*next));
			else if (next && next->toMSecsSinceEpoch() > ev.lastFiredMs)
				text += QStringLiteral("\nNext: %1").arg(timeText(*next));
			else if (ev.repeat == Repeat::Once)
				text += QStringLiteral("\nDone");
		} else {
			text += QStringLiteral("\nOff");
		}
		QStringList where;
		if (ev.useMainStream)
			where << QStringLiteral("OBS stream");
		for (const auto &id : ev.destinationIds)
			if (const Destination *d = Multistream::instance().find(id))
				where << d->name;
		if (!where.isEmpty())
			text += QStringLiteral(" → ") + where.join(QStringLiteral(", "));

		auto *item = new QListWidgetItem(text, events_);
		item->setData(Qt::UserRole, ev.id);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setCheckState(ev.enabled ? Qt::Checked : Qt::Unchecked);
		if (ev.id == keep)
			events_->setCurrentItem(item);
	}
	updatingEvents_ = false;
	refreshHeader();
}

QString SchedulerDock::selectedEventId() const
{
	auto *item = events_ ? events_->currentItem() : nullptr;
	return item ? item->data(Qt::UserRole).toString() : QString();
}

void SchedulerDock::refreshHeader()
{
	bool mainLive = obs_frontend_streaming_active();
	mainStatus_->setText(mainLive ? QStringLiteral("<b style='color:#2ecc71'>● OBS stream LIVE</b>")
				      : QStringLiteral("<span style='color:gray'>● OBS stream offline</span>"));

	auto &s = Scheduler::instance();
	QDateTime now = QDateTime::currentDateTime();
	auto up = s.upcoming();
	if (up) {
		const ScheduledEvent *ev = s.find(up->first);
		nextLabel_->setText(QStringLiteral("Next: <b>%1</b> · %2 (%3)")
					    .arg(ev ? ev->name.toHtmlEscaped() : QString(), timeText(up->second),
						 describeCountdown(now.secsTo(up->second))));
	} else {
		nextLabel_->setText(QStringLiteral("<span style='color:gray'>Nothing scheduled</span>"));
	}

	// Banner: running event, or one about to start.
	bannerA_->disconnect();
	bannerB_->disconnect();
	const auto &active = s.active();
	if (active) {
		QString t = QStringLiteral("<b>ON AIR</b> · %1").arg(active->name.toHtmlEscaped());
		if (active->ending)
			t += QStringLiteral(" — ending…");
		else if (active->stopAt.isValid())
			t += QStringLiteral(" — ends %1 (%2)")
				     .arg(timeText(active->stopAt), describeCountdown(now.secsTo(active->stopAt)));
		else
			t += QStringLiteral(" — no automatic end");
		bannerText_->setText(t);
		banner_->setStyleSheet(QStringLiteral("QFrame { background: rgba(231,76,60,0.18); }"));
		bannerA_->setText(QStringLiteral("End now"));
		bannerA_->setVisible(!active->ending);
		connect(bannerA_, &QPushButton::clicked, this, [this]() {
			if (QMessageBox::question(window(), QStringLiteral("End stream"),
						  QStringLiteral("End the scheduled stream now?")) == QMessageBox::Yes)
				Scheduler::instance().endNow();
		});
		bannerB_->setText(QStringLiteral("Don't auto-end"));
		bannerB_->setVisible(!active->ending && active->stopAt.isValid());
		connect(bannerB_, &QPushButton::clicked, this, []() { Scheduler::instance().cancelAutoStop(); });
		banner_->show();
	} else if (up && now.secsTo(up->second) <= 10 * 60) {
		const ScheduledEvent *ev = s.find(up->first);
		QString id = up->first;
		bannerText_->setText(QStringLiteral("<b>%1</b> goes live %2")
					     .arg(ev ? ev->name.toHtmlEscaped() : QString(),
						  describeCountdown(now.secsTo(up->second))));
		banner_->setStyleSheet(QStringLiteral("QFrame { background: rgba(241,196,15,0.18); }"));
		bannerA_->setText(QStringLiteral("Skip this one"));
		bannerA_->setVisible(true);
		connect(bannerA_, &QPushButton::clicked, this, [id]() { Scheduler::instance().toggleSkipNext(id); });
		bannerB_->setText(QStringLiteral("Start now"));
		bannerB_->setVisible(true);
		connect(bannerB_, &QPushButton::clicked, this, [id]() { Scheduler::instance().runNow(id); });
		banner_->show();
	} else {
		banner_->hide();
	}

	bool hasSel = !selectedEventId().isEmpty();
	editBtn_->setEnabled(hasSel);
	deleteBtn_->setEnabled(hasSel);
	skipBtn_->setEnabled(hasSel);
	runBtn_->setEnabled(hasSel && !active);
	if (hasSel) {
		const ScheduledEvent *ev = s.find(selectedEventId());
		skipBtn_->setText(ev && s.isNextSkipped(*ev) ? QStringLiteral("Undo skip")
							     : QStringLiteral("Skip next"));
	}
}

void SchedulerDock::addDestination()
{
	Destination d;
	d.id = newId();
	d.platform = QStringLiteral("youtube");
	DestinationDialog dlg(d, window());
	if (dlg.exec() == QDialog::Accepted)
		Multistream::instance().upsert(dlg.result());
}

void SchedulerDock::addEvent()
{
	ScheduledEvent ev;
	ev.id = newId();
	ev.repeat = Repeat::Weekly;
	ev.weekdays = weekdayBit(7);
	ev.time = QTime(9, 0);
	ev.durationMinutes = 120;
	EventDialog dlg(ev, window());
	if (dlg.exec() == QDialog::Accepted)
		Scheduler::instance().upsert(dlg.result(), true);
}

void SchedulerDock::editEvent()
{
	const ScheduledEvent *ev = Scheduler::instance().find(selectedEventId());
	if (!ev)
		return;
	EventDialog dlg(*ev, window());
	if (dlg.exec() == QDialog::Accepted)
		Scheduler::instance().upsert(dlg.result(), false);
}

void SchedulerDock::deleteEvent()
{
	const ScheduledEvent *ev = Scheduler::instance().find(selectedEventId());
	if (!ev)
		return;
	if (QMessageBox::question(window(), QStringLiteral("Delete scheduled stream"),
				  QStringLiteral("Delete \"%1\"?").arg(ev->name)) == QMessageBox::Yes)
		Scheduler::instance().remove(ev->id);
}

void SchedulerDock::startAllDestinations()
{
	Multistream::instance().startAll();
}

void SchedulerDock::stopAllDestinations()
{
	Multistream::instance().stopAll();
}

} // namespace ms
