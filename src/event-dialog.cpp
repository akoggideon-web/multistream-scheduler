// Multistream Scheduler for OBS — add / edit a scheduled stream.
#include "event-dialog.hpp"
#include "destinations.hpp"
#include "scheduler.hpp"
#include "ui-util.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>
#include <QTimeEdit>
#include <QVBoxLayout>

namespace ms {

namespace {

QComboBox *sceneCombo(const QString &current, QWidget *parent)
{
	auto *c = new QComboBox(parent);
	c->addItem(QStringLiteral("— Don't change scene —"), QString());
	for (const auto &n : sceneNames())
		c->addItem(n, n);
	if (!current.isEmpty()) {
		int i = c->findData(current);
		if (i < 0) {
			c->addItem(current + QStringLiteral(" (missing)"), current);
			i = c->count() - 1;
		}
		c->setCurrentIndex(i);
	}
	return c;
}

} // namespace

EventDialog::EventDialog(const ScheduledEvent &ev, QWidget *parent) : QDialog(parent), ev_(ev)
{
	setWindowTitle(ev.name.isEmpty() ? QStringLiteral("Schedule a stream")
					 : QStringLiteral("Edit scheduled stream"));
	setMinimumWidth(540);
	auto *root = new QVBoxLayout(this);

	// When
	auto *whenBox = new QGroupBox(QStringLiteral("When"), this);
	auto *form = new QFormLayout(whenBox);
	name_ = new QLineEdit(ev.name, whenBox);
	name_->setPlaceholderText(QStringLiteral("e.g. Sunday Service"));
	form->addRow(QStringLiteral("Name"), name_);

	repeat_ = new QComboBox(whenBox);
	repeat_->addItem(QStringLiteral("Weekly"), static_cast<int>(Repeat::Weekly));
	repeat_->addItem(QStringLiteral("Every day"), static_cast<int>(Repeat::Daily));
	repeat_->addItem(QStringLiteral("One time"), static_cast<int>(Repeat::Once));
	repeat_->setCurrentIndex(repeat_->findData(static_cast<int>(ev.repeat)));
	form->addRow(QStringLiteral("Repeat"), repeat_);

	daysBox_ = new QWidget(whenBox);
	auto *daysLay = new QHBoxLayout(daysBox_);
	daysLay->setContentsMargins(0, 0, 0, 0);
	QLocale loc;
	// Start the row on the locale's first day of the week.
	int first = static_cast<int>(loc.firstDayOfWeek());
	for (int i = 0; i < 7; ++i) {
		int day = (first - 1 + i) % 7 + 1;
		auto *cb = new QCheckBox(loc.dayName(day, QLocale::ShortFormat), daysBox_);
		cb->setChecked(ev.weekdays & weekdayBit(day));
		days_[day - 1] = cb;
		daysLay->addWidget(cb);
		connect(cb, &QCheckBox::toggled, this, &EventDialog::updateUi);
	}
	daysLay->addStretch(1);
	form->addRow(QStringLiteral("Days"), daysBox_);

	date_ = new QDateEdit(ev.date.isValid() ? ev.date : QDate::currentDate(), whenBox);
	date_->setCalendarPopup(true);
	date_->setDisplayFormat(QStringLiteral("ddd d MMM yyyy"));
	form->addRow(QStringLiteral("Date"), date_);

	time_ = new QTimeEdit(ev.time.isValid() ? ev.time : QTime(9, 0), whenBox);
	time_->setDisplayFormat(QStringLiteral("h:mm AP"));
	form->addRow(QStringLiteral("Go live at"), time_);

	auto *durRow = new QHBoxLayout();
	autoStop_ = new QCheckBox(QStringLiteral("End automatically after"), whenBox);
	autoStop_->setChecked(ev.durationMinutes > 0);
	hours_ = new QSpinBox(whenBox);
	hours_->setRange(0, 23);
	hours_->setSuffix(QStringLiteral(" h"));
	minutes_ = new QSpinBox(whenBox);
	minutes_->setRange(0, 59);
	minutes_->setSingleStep(5);
	minutes_->setSuffix(QStringLiteral(" min"));
	int dur = ev.durationMinutes > 0 ? ev.durationMinutes : 120;
	hours_->setValue(dur / 60);
	minutes_->setValue(dur % 60);
	durRow->addWidget(autoStop_);
	durRow->addWidget(hours_);
	durRow->addWidget(minutes_);
	durRow->addStretch(1);
	form->addRow(QString(), durRow);

	next_ = new QLabel(whenBox);
	makeMuted(next_);
	form->addRow(QString(), next_);
	root->addWidget(whenBox);

	// Where
	auto *whereBox = new QGroupBox(QStringLiteral("Where"), this);
	auto *whereLay = new QVBoxLayout(whereBox);
	useMain_ = new QCheckBox(
		QStringLiteral(
			"Start the main OBS stream (Settings → Stream) – destinations set to follow it go live too"),
		whereBox);
	useMain_->setChecked(ev.useMainStream);
	whereLay->addWidget(useMain_);
	whereLay->addWidget(new QLabel(QStringLiteral("Also go live on:"), whereBox));
	dests_ = new QListWidget(whereBox);
	dests_->setMaximumHeight(130);
	for (const auto &d : Multistream::instance().destinations()) {
		QString label = d.name;
		if (d.followMain)
			label += QStringLiteral("   (already follows the OBS stream)");
		if (!d.enabled)
			label += QStringLiteral("   (disabled)");
		auto *item = new QListWidgetItem(label, dests_);
		item->setData(Qt::UserRole, d.id);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setCheckState(ev.destinationIds.contains(d.id) ? Qt::Checked : Qt::Unchecked);
	}
	if (dests_->count() == 0) {
		auto *item = new QListWidgetItem(
			QStringLiteral("No destinations yet – add them in the Destinations tab."), dests_);
		item->setFlags(Qt::NoItemFlags);
	}
	whereLay->addWidget(dests_);
	record_ = new QCheckBox(QStringLiteral("Record as well"), whereBox);
	record_->setChecked(ev.startRecording);
	whereLay->addWidget(record_);
	root->addWidget(whereBox);

	// Scenes
	auto *sceneBox = new QGroupBox(QStringLiteral("Scenes"), this);
	auto *sceneForm = new QFormLayout(sceneBox);
	startScene_ = sceneCombo(ev.startScene, sceneBox);
	sceneForm->addRow(QStringLiteral("Switch to at start"), startScene_);
	auto *endRow = new QHBoxLayout();
	endScene_ = sceneCombo(ev.endScene, sceneBox);
	hold_ = new QSpinBox(sceneBox);
	hold_->setRange(0, 600);
	hold_->setSuffix(QStringLiteral(" s"));
	hold_->setValue(ev.endSceneHoldSeconds);
	endRow->addWidget(endScene_, 1);
	endRow->addWidget(new QLabel(QStringLiteral("hold for"), sceneBox));
	endRow->addWidget(hold_);
	sceneForm->addRow(QStringLiteral("Switch to at end"), endRow);
	root->addWidget(sceneBox);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	ok_ = buttons->button(QDialogButtonBox::Ok);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	root->addWidget(buttons);

	connect(name_, &QLineEdit::textChanged, this, &EventDialog::updateUi);
	connect(repeat_, &QComboBox::currentIndexChanged, this, &EventDialog::updateUi);
	connect(date_, &QDateEdit::dateChanged, this, &EventDialog::updateUi);
	connect(time_, &QTimeEdit::timeChanged, this, &EventDialog::updateUi);
	connect(autoStop_, &QCheckBox::toggled, this, &EventDialog::updateUi);
	connect(hours_, &QSpinBox::valueChanged, this, &EventDialog::updateUi);
	connect(minutes_, &QSpinBox::valueChanged, this, &EventDialog::updateUi);
	connect(endScene_, &QComboBox::currentIndexChanged, this, &EventDialog::updateUi);
	updateUi();
}

void EventDialog::updateUi()
{
	auto rep = static_cast<Repeat>(repeat_->currentData().toInt());
	daysBox_->setVisible(rep == Repeat::Weekly);
	date_->setVisible(rep == Repeat::Once);
	if (auto *form = qobject_cast<QFormLayout *>(daysBox_->parentWidget()->layout())) {
		form->setRowVisible(daysBox_, rep == Repeat::Weekly);
		form->setRowVisible(date_, rep == Repeat::Once);
	}
	hours_->setEnabled(autoStop_->isChecked());
	minutes_->setEnabled(autoStop_->isChecked());
	hold_->setEnabled(!endScene_->currentData().toString().isEmpty());

	ScheduledEvent probe = result();
	QString problem;
	if (probe.name.isEmpty())
		problem = QStringLiteral("Give it a name.");
	else if (probe.repeat == Repeat::Weekly && probe.weekdays == 0)
		problem = QStringLiteral("Pick at least one day.");
	else if (autoStop_->isChecked() && probe.durationMinutes <= 0)
		problem = QStringLiteral("Set how long it runs.");

	if (!problem.isEmpty()) {
		next_->setText(problem);
	} else if (auto next = nextOccurrence(probe, QDateTime::currentDateTime().addSecs(1))) {
		QLocale loc;
		next_->setText(QStringLiteral("Next: %1 (%2)")
				       .arg(loc.toString(*next, QStringLiteral("dddd d MMM, h:mm AP")),
					    describeCountdown(QDateTime::currentDateTime().secsTo(*next))));
	} else {
		next_->setText(QStringLiteral("That time has already passed."));
	}
	ok_->setEnabled(problem.isEmpty());
}

ScheduledEvent EventDialog::result() const
{
	ScheduledEvent ev = ev_;
	ev.name = name_->text().trimmed();
	ev.repeat = static_cast<Repeat>(repeat_->currentData().toInt());
	ev.date = date_->date();
	ev.weekdays = 0;
	for (int d = 1; d <= 7; ++d)
		if (days_[d - 1] && days_[d - 1]->isChecked())
			ev.weekdays |= weekdayBit(d);
	QTime t = time_->time();
	ev.time = QTime(t.hour(), t.minute());
	ev.durationMinutes = autoStop_->isChecked() ? hours_->value() * 60 + minutes_->value() : 0;
	ev.useMainStream = useMain_->isChecked();
	ev.destinationIds.clear();
	for (int i = 0; i < dests_->count(); ++i) {
		auto *item = dests_->item(i);
		if (item->checkState() == Qt::Checked)
			ev.destinationIds << item->data(Qt::UserRole).toString();
	}
	ev.startRecording = record_->isChecked();
	ev.startScene = startScene_->currentData().toString();
	ev.endScene = endScene_->currentData().toString();
	ev.endSceneHoldSeconds = hold_->value();
	return ev;
}

} // namespace ms
