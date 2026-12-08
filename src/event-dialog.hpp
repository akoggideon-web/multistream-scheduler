// Multistream Scheduler for OBS — add / edit a scheduled stream.
#pragma once

#include "schedule.hpp"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTimeEdit;
class QWidget;

namespace ms {

class EventDialog : public QDialog {
	Q_OBJECT
public:
	EventDialog(const ScheduledEvent &ev, QWidget *parent = nullptr);
	ScheduledEvent result() const;

private:
	void updateUi();

	ScheduledEvent ev_;
	QLineEdit *name_ = nullptr;
	QComboBox *repeat_ = nullptr;
	QDateEdit *date_ = nullptr;
	QWidget *daysBox_ = nullptr;
	QCheckBox *days_[7] = {};
	QTimeEdit *time_ = nullptr;
	QCheckBox *autoStop_ = nullptr;
	QSpinBox *hours_ = nullptr;
	QSpinBox *minutes_ = nullptr;
	QCheckBox *useMain_ = nullptr;
	QListWidget *dests_ = nullptr;
	QCheckBox *record_ = nullptr;
	QComboBox *startScene_ = nullptr;
	QComboBox *endScene_ = nullptr;
	QSpinBox *hold_ = nullptr;
	QLabel *next_ = nullptr;
	QPushButton *ok_ = nullptr;
};

} // namespace ms
