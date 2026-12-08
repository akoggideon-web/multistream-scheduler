// Multistream Scheduler for OBS — the control dock.
#pragma once

#include <QFrame>
#include <QWidget>

#include <map>

class QCheckBox;
class QLabel;
class QListWidget;
class QPushButton;
class QToolButton;
class QVBoxLayout;

namespace ms {

class DestinationRow : public QFrame {
	Q_OBJECT
public:
	DestinationRow(const QString &id, QWidget *parent);
	void refresh();

private:
	QString id_;
	QCheckBox *enabled_ = nullptr;
	QLabel *dot_ = nullptr;
	QLabel *name_ = nullptr;
	QLabel *detail_ = nullptr;
	QLabel *status_ = nullptr;
	QPushButton *go_ = nullptr;
	QToolButton *more_ = nullptr;
};

class SchedulerDock : public QWidget {
	Q_OBJECT
public:
	explicit SchedulerDock(QWidget *parent = nullptr);

public slots:
	void startAllDestinations();
	void stopAllDestinations();
	void refreshHeader();

private:
	QWidget *buildDestinationsTab();
	QWidget *buildScheduleTab();
	void rebuildDestinations();
	void rebuildEvents();
	void addDestination();
	void addEvent();
	void editEvent();
	void deleteEvent();
	QString selectedEventId() const;

	QLabel *mainStatus_ = nullptr;
	QLabel *nextLabel_ = nullptr;
	QFrame *banner_ = nullptr;
	QLabel *bannerText_ = nullptr;
	QPushButton *bannerA_ = nullptr;
	QPushButton *bannerB_ = nullptr;

	QVBoxLayout *destList_ = nullptr;
	QLabel *destEmpty_ = nullptr;
	std::map<QString, DestinationRow *> rows_;

	QListWidget *events_ = nullptr;
	QPushButton *editBtn_ = nullptr;
	QPushButton *deleteBtn_ = nullptr;
	QPushButton *skipBtn_ = nullptr;
	QPushButton *runBtn_ = nullptr;
	bool updatingEvents_ = false;
	int lastMinute_ = -1;
};

} // namespace ms
