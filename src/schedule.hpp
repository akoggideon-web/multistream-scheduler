// Multistream Scheduler for OBS — scheduled events and the maths behind them.
#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace ms {

enum class Repeat { Once = 0, Daily = 1, Weekly = 2 };

// Weekday bits follow Qt's dayOfWeek(): Monday = 1 ... Sunday = 7  ->  bit (day - 1).
inline int weekdayBit(int qtDayOfWeek)
{
	return 1 << (qtDayOfWeek - 1);
}

struct ScheduledEvent {
	QString id;
	QString name;
	bool enabled = true;

	Repeat repeat = Repeat::Weekly;
	QDate date;              // used when repeat == Once
	int weekdays = 0;        // used when repeat == Weekly
	QTime time;              // go-live time (local)
	int durationMinutes = 0; // 0 = keep streaming until someone stops it

	bool useMainStream = true;  // press OBS's own "Start Streaming"
	QStringList destinationIds; // extra destinations to take live for this event
	bool startRecording = false;

	QString startScene;           // empty = leave the scene alone
	QString endScene;             // shown before the stream stops
	int endSceneHoldSeconds = 15; // how long the end scene stays up before stopping

	qint64 lastFiredMs = 0; // start time (ms since epoch) of the last occurrence that ran or was skipped

	QJsonObject toJson() const;
	static ScheduledEvent fromJson(const QJsonObject &o);
};

// How long after its start time an occurrence can still begin (e.g. OBS opened late).
constexpr int kLateStartMinutes = 15;

// The earliest go-live time at or after `from`, if any.
std::optional<QDateTime> nextOccurrence(const ScheduledEvent &ev, const QDateTime &from);

// The latest go-live time at or before `at`, if any.
std::optional<QDateTime> previousOccurrence(const ScheduledEvent &ev, const QDateTime &at);

// The occurrence that should start right now, if one is due and hasn't run yet.
std::optional<QDateTime> dueOccurrence(const ScheduledEvent &ev, const QDateTime &now);

// "Weekly · Sun, Wed · 9:45 AM · 2h" style summary.
QString describeRule(const ScheduledEvent &ev);

// "in 2d 3h", "in 4m 12s", ...
QString describeCountdown(qint64 seconds);

QString newId();

} // namespace ms
