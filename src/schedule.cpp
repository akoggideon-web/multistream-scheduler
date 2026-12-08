// Multistream Scheduler for OBS — scheduled events and the maths behind them.
#include "schedule.hpp"

#include <QJsonArray>
#include <QLocale>
#include <QUuid>

#include <algorithm>

namespace ms {

namespace {

bool runsOn(const ScheduledEvent &ev, const QDate &day)
{
	switch (ev.repeat) {
	case Repeat::Once:
		return day == ev.date;
	case Repeat::Daily:
		return true;
	case Repeat::Weekly:
		return (ev.weekdays & weekdayBit(day.dayOfWeek())) != 0;
	}
	return false;
}

bool usable(const ScheduledEvent &ev)
{
	if (!ev.time.isValid())
		return false;
	if (ev.repeat == Repeat::Once && !ev.date.isValid())
		return false;
	if (ev.repeat == Repeat::Weekly && ev.weekdays == 0)
		return false;
	return true;
}

QDateTime startOn(const ScheduledEvent &ev, const QDate &day)
{
	// Local time; Qt resolves daylight-saving gaps by moving forward.
	return QDateTime(day, QTime(ev.time.hour(), ev.time.minute(), 0));
}

} // namespace

std::optional<QDateTime> nextOccurrence(const ScheduledEvent &ev, const QDateTime &from)
{
	if (!usable(ev))
		return std::nullopt;
	if (ev.repeat == Repeat::Once) {
		QDateTime t = startOn(ev, ev.date);
		return t >= from ? std::optional<QDateTime>(t) : std::nullopt;
	}
	QDate day = from.date();
	for (int i = 0; i < 8; ++i, day = day.addDays(1)) {
		if (!runsOn(ev, day))
			continue;
		QDateTime t = startOn(ev, day);
		if (t >= from)
			return t;
	}
	return std::nullopt;
}

std::optional<QDateTime> previousOccurrence(const ScheduledEvent &ev, const QDateTime &at)
{
	if (!usable(ev))
		return std::nullopt;
	if (ev.repeat == Repeat::Once) {
		QDateTime t = startOn(ev, ev.date);
		return t <= at ? std::optional<QDateTime>(t) : std::nullopt;
	}
	QDate day = at.date();
	for (int i = 0; i < 8; ++i, day = day.addDays(-1)) {
		if (!runsOn(ev, day))
			continue;
		QDateTime t = startOn(ev, day);
		if (t <= at)
			return t;
	}
	return std::nullopt;
}

std::optional<QDateTime> dueOccurrence(const ScheduledEvent &ev, const QDateTime &now)
{
	if (!ev.enabled)
		return std::nullopt;
	auto prev = previousOccurrence(ev, now);
	if (!prev)
		return std::nullopt;
	if (prev->toMSecsSinceEpoch() <= ev.lastFiredMs)
		return std::nullopt; // already ran (or was skipped)
	qint64 lateSecs = prev->secsTo(now);
	int window = kLateStartMinutes * 60;
	if (ev.durationMinutes > 0)
		window = std::min(window, ev.durationMinutes * 60);
	if (lateSecs > window)
		return std::nullopt; // missed it
	return prev;
}

QString describeRule(const ScheduledEvent &ev)
{
	QLocale loc;
	QString when;
	switch (ev.repeat) {
	case Repeat::Once:
		when = loc.toString(ev.date, QStringLiteral("ddd d MMM yyyy"));
		break;
	case Repeat::Daily:
		when = QStringLiteral("Every day");
		break;
	case Repeat::Weekly: {
		QStringList days;
		for (int d = 1; d <= 7; ++d)
			if (ev.weekdays & weekdayBit(d))
				days << loc.dayName(d, QLocale::ShortFormat);
		when = days.size() == 7 ? QStringLiteral("Every day")
					: QStringLiteral("Weekly · ") + days.join(QStringLiteral(", "));
		break;
	}
	}
	QString s = when + QStringLiteral(" · ") + loc.toString(ev.time, QLocale::ShortFormat);
	if (ev.durationMinutes > 0) {
		int h = ev.durationMinutes / 60, m = ev.durationMinutes % 60;
		QString dur = h ? QStringLiteral("%1h").arg(h) : QString();
		if (m)
			dur += QStringLiteral("%1m").arg(m);
		s += QStringLiteral(" · ") + dur;
	}
	return s;
}

QString describeCountdown(qint64 secs)
{
	if (secs < 0)
		secs = 0;
	qint64 d = secs / 86400, h = (secs % 86400) / 3600, m = (secs % 3600) / 60, s = secs % 60;
	if (d > 0)
		return QStringLiteral("in %1d %2h").arg(d).arg(h);
	if (h > 0)
		return QStringLiteral("in %1h %2m").arg(h).arg(m);
	if (m > 0)
		return QStringLiteral("in %1m %2s").arg(m).arg(s);
	return QStringLiteral("in %1s").arg(s);
}

QString newId()
{
	return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QJsonObject ScheduledEvent::toJson() const
{
	QJsonObject o;
	o[QStringLiteral("id")] = id;
	o[QStringLiteral("name")] = name;
	o[QStringLiteral("enabled")] = enabled;
	o[QStringLiteral("repeat")] = static_cast<int>(repeat);
	o[QStringLiteral("date")] = date.toString(Qt::ISODate);
	o[QStringLiteral("weekdays")] = weekdays;
	o[QStringLiteral("time")] = time.toString(QStringLiteral("HH:mm"));
	o[QStringLiteral("durationMinutes")] = durationMinutes;
	o[QStringLiteral("useMainStream")] = useMainStream;
	o[QStringLiteral("destinations")] = QJsonArray::fromStringList(destinationIds);
	o[QStringLiteral("startRecording")] = startRecording;
	o[QStringLiteral("startScene")] = startScene;
	o[QStringLiteral("endScene")] = endScene;
	o[QStringLiteral("endSceneHoldSeconds")] = endSceneHoldSeconds;
	o[QStringLiteral("lastFiredMs")] = QString::number(lastFiredMs);
	return o;
}

ScheduledEvent ScheduledEvent::fromJson(const QJsonObject &o)
{
	ScheduledEvent ev;
	ev.id = o.value(QStringLiteral("id")).toString();
	if (ev.id.isEmpty())
		ev.id = newId();
	ev.name = o.value(QStringLiteral("name")).toString();
	ev.enabled = o.value(QStringLiteral("enabled")).toBool(true);
	ev.repeat = static_cast<Repeat>(std::clamp(o.value(QStringLiteral("repeat")).toInt(2), 0, 2));
	ev.date = QDate::fromString(o.value(QStringLiteral("date")).toString(), Qt::ISODate);
	ev.weekdays = o.value(QStringLiteral("weekdays")).toInt();
	ev.time = QTime::fromString(o.value(QStringLiteral("time")).toString(), QStringLiteral("HH:mm"));
	ev.durationMinutes = o.value(QStringLiteral("durationMinutes")).toInt();
	ev.useMainStream = o.value(QStringLiteral("useMainStream")).toBool(true);
	for (const auto &v : o.value(QStringLiteral("destinations")).toArray())
		ev.destinationIds << v.toString();
	ev.startRecording = o.value(QStringLiteral("startRecording")).toBool();
	ev.startScene = o.value(QStringLiteral("startScene")).toString();
	ev.endScene = o.value(QStringLiteral("endScene")).toString();
	ev.endSceneHoldSeconds = o.value(QStringLiteral("endSceneHoldSeconds")).toInt(15);
	ev.lastFiredMs = o.value(QStringLiteral("lastFiredMs")).toString().toLongLong();
	return ev;
}

} // namespace ms
