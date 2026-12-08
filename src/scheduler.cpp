// Multistream Scheduler for OBS — runs scheduled events inside OBS.
#include "scheduler.hpp"
#include "destinations.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>

namespace ms {

bool switchToScene(const QString &name)
{
	if (name.isEmpty())
		return false;
	obs_source_t *src = obs_get_source_by_name(name.toUtf8().constData());
	if (!src) {
		obs_log(LOG_WARNING, "scene '%s' not found", name.toUtf8().constData());
		return false;
	}
	if (obs_frontend_preview_program_mode_active()) {
		// Studio mode: put it in preview, then take it to program with the current transition.
		obs_frontend_set_current_preview_scene(src);
		obs_frontend_preview_program_trigger_transition();
	} else {
		obs_frontend_set_current_scene(src);
	}
	obs_source_release(src);
	return true;
}

QStringList sceneNames()
{
	QStringList names;
	char **scenes = obs_frontend_get_scene_names();
	for (char **s = scenes; s && *s; ++s)
		names << QString::fromUtf8(*s);
	bfree(scenes);
	return names;
}

Scheduler &Scheduler::instance()
{
	static Scheduler s;
	return s;
}

void Scheduler::load(const QString &configDir)
{
	QDir().mkpath(configDir);
	path_ = configDir + QStringLiteral("/schedule.json");
	QFile f(path_);
	if (f.open(QIODevice::ReadOnly)) {
		const auto arr =
			QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("events")).toArray();
		for (const auto &v : arr)
			events_.push_back(ScheduledEvent::fromJson(v.toObject()));
	}
	timer_.setInterval(1000);
	connect(&timer_, &QTimer::timeout, this, &Scheduler::tick);
	timer_.start();
}

void Scheduler::save() const
{
	if (path_.isEmpty())
		return;
	QJsonArray arr;
	for (const auto &e : events_)
		arr.append(e.toJson());
	QJsonObject root;
	root[QStringLiteral("events")] = arr;
	QFile f(path_);
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
		f.write(QJsonDocument(root).toJson());
}

const ScheduledEvent *Scheduler::find(const QString &id) const
{
	for (const auto &e : events_)
		if (e.id == id)
			return &e;
	return nullptr;
}

void Scheduler::upsert(ScheduledEvent ev, bool isNew)
{
	// Don't fire an occurrence that was already in the past when the event was saved.
	if (auto prev = previousOccurrence(ev, QDateTime::currentDateTime()))
		ev.lastFiredMs = std::max(ev.lastFiredMs, prev->toMSecsSinceEpoch());
	if (isNew) {
		events_.push_back(ev);
	} else {
		auto it = std::find_if(events_.begin(), events_.end(),
				       [&](const ScheduledEvent &e) { return e.id == ev.id; });
		if (it != events_.end())
			*it = ev;
		else
			events_.push_back(ev);
	}
	save();
	emit eventsChanged();
}

void Scheduler::remove(const QString &id)
{
	events_.erase(std::remove_if(events_.begin(), events_.end(),
				     [&](const ScheduledEvent &e) { return e.id == id; }),
		      events_.end());
	save();
	emit eventsChanged();
}

void Scheduler::setEnabled(const QString &id, bool enabled)
{
	for (auto &e : events_) {
		if (e.id != id)
			continue;
		e.enabled = enabled;
		if (enabled) // turning it back on shouldn't start something that began earlier
			if (auto prev = previousOccurrence(e, QDateTime::currentDateTime()))
				e.lastFiredMs = std::max(e.lastFiredMs, prev->toMSecsSinceEpoch());
	}
	save();
	emit eventsChanged();
}

bool Scheduler::isNextSkipped(const ScheduledEvent &ev) const
{
	auto next = nextOccurrence(ev, QDateTime::currentDateTime());
	return next && next->toMSecsSinceEpoch() <= ev.lastFiredMs;
}

void Scheduler::toggleSkipNext(const QString &id)
{
	QDateTime now = QDateTime::currentDateTime();
	for (auto &e : events_) {
		if (e.id != id)
			continue;
		auto next = nextOccurrence(e, now);
		if (!next)
			return;
		if (next->toMSecsSinceEpoch() <= e.lastFiredMs) {
			auto prev = previousOccurrence(e, now);
			e.lastFiredMs = prev ? prev->toMSecsSinceEpoch() : 0;
		} else {
			e.lastFiredMs = next->toMSecsSinceEpoch();
		}
	}
	save();
	emit eventsChanged();
}

std::optional<std::pair<QString, QDateTime>> Scheduler::upcoming() const
{
	QDateTime now = QDateTime::currentDateTime();
	std::optional<std::pair<QString, QDateTime>> best;
	for (const auto &e : events_) {
		if (!e.enabled)
			continue;
		// Look past a skipped occurrence to the one after it.
		QDateTime from = now;
		for (int i = 0; i < 3; ++i) {
			auto next = nextOccurrence(e, from);
			if (!next)
				break;
			if (next->toMSecsSinceEpoch() > e.lastFiredMs) {
				if (!best || *next < best->second)
					best = std::make_pair(e.id, *next);
				break;
			}
			from = next->addSecs(60);
		}
	}
	return best;
}

void Scheduler::tick()
{
	QDateTime now = QDateTime::currentDateTime();

	if (active_ && !active_->ending && active_->stopAt.isValid() && now >= active_->stopAt)
		endNow();

	if (!active_) {
		for (auto &e : events_) {
			if (auto due = dueOccurrence(e, now)) {
				fire(e, *due);
				break;
			}
		}
	}
	emit ticked();
}

void Scheduler::runNow(const QString &id)
{
	for (auto &e : events_)
		if (e.id == id) {
			if (active_)
				return;
			fire(e, QDateTime::currentDateTime());
			return;
		}
}

void Scheduler::fire(ScheduledEvent &ev, const QDateTime &occurrence)
{
	ev.lastFiredMs = std::max(ev.lastFiredMs, occurrence.toMSecsSinceEpoch());
	save();

	obs_log(LOG_INFO, "scheduled event '%s' starting", ev.name.toUtf8().constData());

	ActiveEvent a;
	a.eventId = ev.id;
	a.name = ev.name;
	a.startedAt = QDateTime::currentDateTime();
	if (ev.durationMinutes > 0)
		a.stopAt = occurrence.addSecs(ev.durationMinutes * 60LL);
	if (a.stopAt.isValid() && a.stopAt <= a.startedAt) // "Run now" on an old occurrence
		a.stopAt = a.startedAt.addSecs(ev.durationMinutes * 60LL);
	a.usedMainStream = ev.useMainStream;
	a.destinationIds = ev.destinationIds;
	a.endScene = ev.endScene;
	a.endSceneHoldSeconds = ev.endSceneHoldSeconds;

	if (!ev.startScene.isEmpty())
		switchToScene(ev.startScene);

	if (ev.useMainStream && !obs_frontend_streaming_active())
		obs_frontend_streaming_start(); // follow-main destinations join when it's up

	Multistream::instance().startWithMain(ev.destinationIds);

	if (ev.startRecording && !obs_frontend_recording_active()) {
		obs_frontend_recording_start();
		a.startedRecording = true;
	}

	active_ = a;
	emit activeChanged();
	emit eventsChanged();
}

void Scheduler::endNow()
{
	if (!active_ || active_->ending)
		return;
	active_->ending = true;
	emit activeChanged();
	int hold = 0;
	if (!active_->endScene.isEmpty() && switchToScene(active_->endScene))
		hold = std::max(0, active_->endSceneHoldSeconds);
	QTimer::singleShot(hold * 1000, this, &Scheduler::finishActive);
}

void Scheduler::finishActive()
{
	if (!active_)
		return;
	ActiveEvent a = *active_;
	active_.reset();
	obs_log(LOG_INFO, "scheduled event '%s' ending", a.name.toUtf8().constData());

	for (const auto &id : a.destinationIds)
		Multistream::instance().stop(id);
	if (a.usedMainStream && obs_frontend_streaming_active())
		obs_frontend_streaming_stop();
	if (a.startedRecording && obs_frontend_recording_active())
		obs_frontend_recording_stop();
	emit activeChanged();
}

void Scheduler::cancelAutoStop()
{
	if (!active_)
		return;
	active_->stopAt = QDateTime();
	emit activeChanged();
}

void Scheduler::onMainStreamStopped()
{
	// Someone pressed Stop Streaming during an event that relied on it: the event is over.
	if (active_ && active_->usedMainStream && !active_->ending) {
		active_.reset();
		emit activeChanged();
	}
}

void Scheduler::shutdown()
{
	timer_.stop();
	save();
}

} // namespace ms
