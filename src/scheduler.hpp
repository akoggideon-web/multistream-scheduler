// Multistream Scheduler for OBS — runs scheduled events inside OBS.
#pragma once

#include "schedule.hpp"

#include <QObject>
#include <QTimer>

#include <optional>
#include <vector>

namespace ms {

struct ActiveEvent {
	QString eventId;
	QString name;
	QDateTime startedAt;
	QDateTime stopAt; // invalid = no automatic stop
	bool usedMainStream = false;
	bool startedRecording = false;
	QStringList destinationIds;
	QString endScene;
	int endSceneHoldSeconds = 0;
	bool ending = false;
};

class Scheduler : public QObject {
	Q_OBJECT
public:
	static Scheduler &instance();

	void load(const QString &configDir);
	void save() const;

	const std::vector<ScheduledEvent> &events() const { return events_; }
	const ScheduledEvent *find(const QString &id) const;
	void upsert(ScheduledEvent ev, bool isNew);
	void remove(const QString &id);
	void setEnabled(const QString &id, bool enabled);

	bool isNextSkipped(const ScheduledEvent &ev) const;
	void toggleSkipNext(const QString &id);

	void runNow(const QString &id); // start it now (stops after its duration from now)
	void endNow();                  // end the running event (end scene, then stop)
	void cancelAutoStop();

	const std::optional<ActiveEvent> &active() const { return active_; }

	// Soonest upcoming enabled, non-skipped occurrence.
	std::optional<std::pair<QString, QDateTime>> upcoming() const;

	void onMainStreamStopped();
	void shutdown();

signals:
	void eventsChanged();
	void activeChanged();
	void ticked();

private:
	Scheduler() = default;
	void tick();
	void fire(ScheduledEvent &ev, const QDateTime &occurrence);
	void finishActive();

	QString path_;
	std::vector<ScheduledEvent> events_;
	std::optional<ActiveEvent> active_;
	QTimer timer_;
};

bool switchToScene(const QString &name);
QStringList sceneNames();

} // namespace ms
