// Multistream Scheduler for OBS — extra stream destinations (YouTube, Facebook, Twitch, ...).
#include "destinations.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaObject>
#include <QTimer>

#include <algorithm>

namespace ms {

// ---------------------------------------------------------------------------
// Platforms

const std::vector<PlatformPreset> &platformPresets()
{
	static const std::vector<PlatformPreset> presets = {
		{"youtube", "YouTube", "rtmps://a.rtmps.youtube.com:443/live2",
		 "YouTube Studio → Go live → Stream → copy the Stream key."},
		{"facebook", "Facebook", "rtmps://live-api-s.facebook.com:443/rtmp/",
		 "Facebook Live Producer → Streaming software → copy the Stream key."},
		{"instagram", "Instagram", "",
		 "Instagram on desktop → Create → Live video → copy the Stream URL and Stream key (both change every stream)."},
		{"twitch", "Twitch", "rtmp://ingest.global-contribute.live-video.net/app",
		 "Twitch Creator Dashboard → Settings → Stream → copy the Primary Stream key."},
		{"kick", "Kick", "", "Kick dashboard → Settings → Stream URL & Key → copy both."},
		{"tiktok", "TikTok LIVE", "",
		 "TikTok LIVE Studio / LIVE Producer → copy the Server URL and Stream key."},
		{"linkedin", "LinkedIn Live", "",
		 "LinkedIn → Go live → Stream setup → copy the Stream URL and Stream key."},
		{"x", "X (Twitter)", "", "X Media Studio → Producer → Sources → copy the RTMP URL and Stream key."},
		{"vimeo", "Vimeo", "rtmps://rtmp-global.cloud.vimeo.com:443/live",
		 "Vimeo → Live event → Connect with RTMP → copy the Stream key."},
		{"restream", "Restream", "rtmp://live.restream.io/live",
		 "Restream dashboard → Stream settings → copy the Stream key."},
		{"boxcast", "BoxCast", "", "BoxCast → Sources → RTMP → copy the URL and Stream key."},
		{"custom", "Custom RTMP / RTMPS / SRT", "",
		 "Paste the server URL (rtmp://, rtmps:// or srt://) and stream key from your platform."},
	};
	return presets;
}

const PlatformPreset *findPreset(const QString &key)
{
	for (const auto &p : platformPresets())
		if (key == QLatin1String(p.key))
			return &p;
	return nullptr;
}

// ---------------------------------------------------------------------------
// Destination <-> JSON

QJsonObject Destination::toJson() const
{
	QJsonObject o;
	o[QStringLiteral("id")] = id;
	o[QStringLiteral("name")] = name;
	o[QStringLiteral("platform")] = platform;
	o[QStringLiteral("server")] = server;
	o[QStringLiteral("key")] = streamKey;
	o[QStringLiteral("enabled")] = enabled;
	o[QStringLiteral("followMain")] = followMain;
	o[QStringLiteral("ownEncoder")] = ownEncoder;
	o[QStringLiteral("videoEncoder")] = videoEncoder;
	o[QStringLiteral("videoBitrate")] = videoBitrate;
	o[QStringLiteral("outputHeight")] = outputHeight;
	o[QStringLiteral("audioBitrate")] = audioBitrate;
	return o;
}

Destination Destination::fromJson(const QJsonObject &o)
{
	Destination d;
	d.id = o.value(QStringLiteral("id")).toString();
	d.name = o.value(QStringLiteral("name")).toString();
	d.platform = o.value(QStringLiteral("platform")).toString(QStringLiteral("custom"));
	d.server = o.value(QStringLiteral("server")).toString();
	d.streamKey = o.value(QStringLiteral("key")).toString();
	d.enabled = o.value(QStringLiteral("enabled")).toBool(true);
	d.followMain = o.value(QStringLiteral("followMain")).toBool(true);
	d.ownEncoder = o.value(QStringLiteral("ownEncoder")).toBool(false);
	d.videoEncoder = o.value(QStringLiteral("videoEncoder")).toString();
	d.videoBitrate = o.value(QStringLiteral("videoBitrate")).toInt(6000);
	d.outputHeight = o.value(QStringLiteral("outputHeight")).toInt(0);
	d.audioBitrate = o.value(QStringLiteral("audioBitrate")).toInt(160);
	return d;
}

// ---------------------------------------------------------------------------
// Encoders

namespace {

int hardwareRank(const QString &id)
{
	const QString l = id.toLower();
	if (l.contains(QLatin1String("nvenc")))
		return 0;
	if (l.contains(QLatin1String("apple")) || l.contains(QLatin1String("videotoolbox")))
		return 1;
	if (l.contains(QLatin1String("qsv")))
		return 2;
	if (l.contains(QLatin1String("amf")) || l.contains(QLatin1String("amd")))
		return 3;
	if (l.contains(QLatin1String("vaapi")))
		return 4;
	return 9; // software (x264) last
}

QString outputErrorText(int code)
{
	switch (code) {
	case OBS_OUTPUT_BAD_PATH:
		return QStringLiteral("Bad server URL");
	case OBS_OUTPUT_CONNECT_FAILED:
		return QStringLiteral("Couldn't connect to the server");
	case OBS_OUTPUT_INVALID_STREAM:
		return QStringLiteral("Stream key rejected");
	case OBS_OUTPUT_DISCONNECTED:
		return QStringLiteral("Disconnected");
	case OBS_OUTPUT_UNSUPPORTED:
		return QStringLiteral("Format not supported by this server");
	case OBS_OUTPUT_ENCODE_ERROR:
		return QStringLiteral("Encoder error");
	default:
		return QStringLiteral("Stream error");
	}
}

} // namespace

std::vector<EncoderChoice> availableVideoEncoders()
{
	std::vector<EncoderChoice> list;
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_encoder_types(i, &id); ++i) {
		if (obs_get_encoder_type(id) != OBS_ENCODER_VIDEO)
			continue;
		const char *codec = obs_get_encoder_codec(id);
		if (!codec || strcmp(codec, "h264") != 0)
			continue;
		if (obs_get_encoder_caps(id) & (OBS_ENCODER_CAP_DEPRECATED | OBS_ENCODER_CAP_INTERNAL))
			continue;
		const char *name = obs_encoder_get_display_name(id);
		list.push_back({QString::fromUtf8(id), QString::fromUtf8(name ? name : id)});
	}
	std::stable_sort(list.begin(), list.end(), [](const EncoderChoice &a, const EncoderChoice &b) {
		return hardwareRank(a.id) < hardwareRank(b.id);
	});
	return list;
}

QString stateText(const LinkStatus &s)
{
	switch (s.state) {
	case LinkState::Offline:
		return s.message.isEmpty() ? QStringLiteral("Offline") : s.message;
	case LinkState::Starting:
		return QStringLiteral("Connecting…");
	case LinkState::Live: {
		qint64 secs = s.liveSince.isValid() ? s.liveSince.secsTo(QDateTime::currentDateTime()) : 0;
		QString t = QStringLiteral("%1:%2:%3")
				    .arg(secs / 3600)
				    .arg((secs % 3600) / 60, 2, 10, QLatin1Char('0'))
				    .arg(secs % 60, 2, 10, QLatin1Char('0'));
		QString txt = QStringLiteral("LIVE %1 · %2 Mb/s").arg(t).arg(s.kbps / 1000.0, 0, 'f', 1);
		if (s.droppedFrames > 0 && s.totalFrames > 0)
			txt += QStringLiteral(" · %1% dropped").arg(100.0 * s.droppedFrames / s.totalFrames, 0, 'f', 1);
		return txt;
	}
	case LinkState::Reconnecting:
		return QStringLiteral("Reconnecting…");
	case LinkState::Stopping:
		return QStringLiteral("Stopping…");
	case LinkState::Error:
		return s.message.isEmpty() ? QStringLiteral("Error") : s.message;
	}
	return QString();
}

// ---------------------------------------------------------------------------
// Multistream

struct Multistream::Link {
	QString id;
	obs_output_t *output = nullptr;
	obs_service_t *service = nullptr;
	obs_encoder_t *venc = nullptr;
	obs_encoder_t *aenc = nullptr;
	bool ownEncoders = false;
	uint64_t lastBytes = 0;
	qint64 lastSampleMs = 0;
};

Multistream::~Multistream() = default;

Multistream &Multistream::instance()
{
	static Multistream m;
	return m;
}

void Multistream::load(const QString &configDir)
{
	QDir().mkpath(configDir);
	path_ = configDir + QStringLiteral("/destinations.json");
	QFile f(path_);
	if (!f.open(QIODevice::ReadOnly))
		return;
	const auto arr = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("destinations")).toArray();
	dests_.clear();
	for (const auto &v : arr) {
		Destination d = Destination::fromJson(v.toObject());
		if (!d.id.isEmpty())
			dests_.push_back(d);
	}
}

void Multistream::save() const
{
	if (path_.isEmpty())
		return;
	QJsonArray arr;
	for (const auto &d : dests_)
		arr.append(d.toJson());
	QJsonObject root;
	root[QStringLiteral("destinations")] = arr;
	QFile f(path_);
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
		f.write(QJsonDocument(root).toJson());
}

const Destination *Multistream::find(const QString &id) const
{
	for (const auto &d : dests_)
		if (d.id == id)
			return &d;
	return nullptr;
}

void Multistream::upsert(const Destination &d)
{
	auto it = std::find_if(dests_.begin(), dests_.end(), [&](const Destination &x) { return x.id == d.id; });
	if (it != dests_.end())
		*it = d;
	else
		dests_.push_back(d);
	save();
	emit listChanged();
}

void Multistream::remove(const QString &id)
{
	stop(id);
	dests_.erase(std::remove_if(dests_.begin(), dests_.end(), [&](const Destination &x) { return x.id == id; }),
		     dests_.end());
	save();
	emit listChanged();
}

void Multistream::move(const QString &id, int delta)
{
	auto it = std::find_if(dests_.begin(), dests_.end(), [&](const Destination &x) { return x.id == id; });
	if (it == dests_.end())
		return;
	long idx = it - dests_.begin();
	long to = std::clamp(idx + delta, 0L, static_cast<long>(dests_.size()) - 1);
	if (to == idx)
		return;
	std::swap(dests_[idx], dests_[to]);
	save();
	emit listChanged();
}

LinkStatus Multistream::status(const QString &id) const
{
	auto it = status_.find(id);
	return it == status_.end() ? LinkStatus() : it->second;
}

bool Multistream::anyActive() const
{
	return !links_.empty();
}

void Multistream::setState(const QString &id, LinkState s, const QString &msg)
{
	LinkStatus &st = status_[id];
	st.state = s;
	st.message = msg;
	if (s == LinkState::Live && !st.liveSince.isValid())
		st.liveSince = QDateTime::currentDateTime();
	if (s == LinkState::Offline || s == LinkState::Error) {
		st.liveSince = QDateTime();
		st.kbps = 0;
		st.droppedFrames = st.totalFrames = 0;
	}
	emit statusChanged(id);
}

QString Multistream::start(const QString &id)
{
	const Destination *d = find(id);
	if (!d)
		return QStringLiteral("Unknown destination");
	if (links_.count(id))
		return QString(); // already running
	if (d->server.trimmed().isEmpty()) {
		setState(id, LinkState::Error, QStringLiteral("No server URL"));
		return QStringLiteral("No server URL set");
	}

	auto link = std::make_unique<Link>();
	link->id = id;
	const QByteArray outName = (QStringLiteral("Multistream: ") + d->name).toUtf8();

	// Encoders
	if (d->ownEncoder) {
		QString encId = d->videoEncoder;
		if (encId.isEmpty() || !obs_get_encoder_codec(encId.toUtf8().constData())) {
			auto encs = availableVideoEncoders();
			encId = encs.empty() ? QStringLiteral("obs_x264") : encs.front().id;
		}
		obs_data_t *vs = obs_encoder_defaults(encId.toUtf8().constData());
		if (!vs)
			vs = obs_data_create();
		obs_data_set_int(vs, "bitrate", d->videoBitrate);
		obs_data_set_int(vs, "keyint_sec", 2);
		if (hardwareRank(encId) != 1) // Apple VideoToolbox: keep its default (CBR is Apple-silicon only)
			obs_data_set_string(vs, "rate_control", "CBR");
		link->venc = obs_video_encoder_create(encId.toUtf8().constData(), outName.constData(), vs, nullptr);
		obs_data_release(vs);

		const char *aacId = obs_get_encoder_codec("ffmpeg_aac") ? "ffmpeg_aac" : "CoreAudio_AAC";
		obs_data_t *as = obs_data_create();
		obs_data_set_int(as, "bitrate", d->audioBitrate);
		link->aenc = obs_audio_encoder_create(aacId, outName.constData(), as, 0, nullptr);
		obs_data_release(as);

		if (!link->venc || !link->aenc) {
			releaseLink(*link, true);
			setState(id, LinkState::Error, QStringLiteral("Couldn't create encoder"));
			return QStringLiteral("Couldn't create the encoder");
		}
		obs_encoder_set_video(link->venc, obs_get_video());
		obs_encoder_set_audio(link->aenc, obs_get_audio());

		obs_video_info ovi = {};
		if (d->outputHeight > 0 && obs_get_video_info(&ovi) &&
		    static_cast<uint32_t>(d->outputHeight) < ovi.output_height) {
			uint32_t h = static_cast<uint32_t>(d->outputHeight);
			uint32_t w = (ovi.output_width * h / ovi.output_height) & ~1u;
			obs_encoder_set_scaled_size(link->venc, w, h);
		}
		link->ownEncoders = true;
	} else {
		obs_output_t *main = obs_frontend_get_streaming_output();
		bool mainLive = main && obs_output_active(main);
		if (mainLive) {
			link->venc = obs_output_get_video_encoder(main);
			link->aenc = obs_output_get_audio_encoder(main, 0);
		}
		obs_output_release(main);
		if (!mainLive || !link->venc || !link->aenc) {
			setState(id, LinkState::Offline, QStringLiteral("Waiting for OBS stream"));
			pendingWithMain_.insert(id);
			return QStringLiteral(
				"This destination shares the main OBS stream's encoder, so it goes live when you press "
				"Start Streaming. (Switch it to its own encoder to stream it on its own.)");
		}
	}

	// Service + output
	obs_data_t *ss = obs_data_create();
	obs_data_set_string(ss, "server", d->server.trimmed().toUtf8().constData());
	obs_data_set_string(ss, "key", d->streamKey.trimmed().toUtf8().constData());
	obs_data_set_bool(ss, "use_auth", false);
	link->service = obs_service_create_private("rtmp_custom", outName.constData(), ss);
	obs_data_release(ss);

	const char *type = link->service ? obs_service_get_preferred_output_type(link->service) : nullptr;
	link->output = obs_output_create(type ? type : "rtmp_output", outName.constData(), nullptr, nullptr);
	if (!link->service || !link->output) {
		releaseLink(*link, true);
		setState(id, LinkState::Error, QStringLiteral("Couldn't create output"));
		return QStringLiteral("Couldn't create the stream output");
	}
	obs_output_set_service(link->output, link->service);
	obs_output_set_video_encoder(link->output, link->venc);
	obs_output_set_audio_encoder(link->output, link->aenc, 0);
	obs_output_set_reconnect_settings(link->output, 25, 5);

	signal_handler_t *sh = obs_output_get_signal_handler(link->output);
	signal_handler_connect(sh, "start", onStart, link.get());
	signal_handler_connect(sh, "stop", onStop, link.get());
	signal_handler_connect(sh, "reconnect", onReconnect, link.get());
	signal_handler_connect(sh, "reconnect_success", onReconnected, link.get());

	Link *raw = link.get();
	links_[id] = std::move(link);
	pendingWithMain_.remove(id);
	setState(id, LinkState::Starting);

	if (!obs_output_start(raw->output)) {
		const char *err = obs_output_get_last_error(raw->output);
		QString msg = err && *err ? QString::fromUtf8(err) : QStringLiteral("Couldn't start");
		obs_log(LOG_WARNING, "[%s] failed to start: %s", d->name.toUtf8().constData(),
			msg.toUtf8().constData());
		releaseLink(*raw, true);
		links_.erase(id);
		setState(id, LinkState::Error, msg);
		return msg;
	}
	obs_log(LOG_INFO, "[%s] starting (%s encoder)", d->name.toUtf8().constData(),
		raw->ownEncoders ? "own" : "shared");
	return QString();
}

void Multistream::stop(const QString &id)
{
	pendingWithMain_.remove(id);
	auto it = links_.find(id);
	if (it == links_.end()) {
		if (status_[id].state != LinkState::Error)
			setState(id, LinkState::Offline);
		return;
	}
	setState(id, LinkState::Stopping);
	obs_output_stop(it->second->output);
	// If the output never got going there may be no "stop" signal; tidy up after a moment.
	QTimer::singleShot(6000, this, [this, id]() {
		auto it2 = links_.find(id);
		if (it2 != links_.end() && !obs_output_active(it2->second->output))
			finish(id, OBS_OUTPUT_SUCCESS, QString());
	});
}

void Multistream::startAll()
{
	for (const auto &d : dests_)
		if (d.enabled)
			start(d.id);
}

void Multistream::stopAll()
{
	pendingWithMain_.clear();
	std::vector<QString> ids;
	for (const auto &kv : links_)
		ids.push_back(kv.first);
	for (const auto &id : ids)
		stop(id);
}

void Multistream::startWithMain(const QStringList &ids)
{
	obs_output_t *main = obs_frontend_get_streaming_output();
	bool mainLive = main && obs_output_active(main);
	obs_output_release(main);
	for (const auto &id : ids) {
		const Destination *d = find(id);
		if (!d)
			continue;
		if (mainLive || d->ownEncoder)
			start(id);
		else
			pendingWithMain_.insert(id);
	}
}

void Multistream::onMainStreamStarted()
{
	QSet<QString> want = pendingWithMain_;
	pendingWithMain_.clear();
	for (const auto &d : dests_)
		if (d.enabled && d.followMain)
			want.insert(d.id);
	for (const auto &d : dests_) // keep the list order
		if (want.contains(d.id))
			start(d.id);
}

void Multistream::onMainStreamStopping()
{
	pendingWithMain_.clear();
	std::vector<QString> ids;
	for (const auto &kv : links_) {
		const Destination *d = find(kv.first);
		// Shared-encoder links can't outlive the main stream; follow-main links stop with it by design.
		if (!kv.second->ownEncoders || (d && d->followMain))
			ids.push_back(kv.first);
	}
	for (const auto &id : ids)
		stop(id);
}

void Multistream::shutdown()
{
	pendingWithMain_.clear();
	for (auto &kv : links_)
		releaseLink(*kv.second, true);
	links_.clear();
}

void Multistream::releaseLink(Link &l, bool force)
{
	if (l.output) {
		signal_handler_t *sh = obs_output_get_signal_handler(l.output);
		signal_handler_disconnect(sh, "start", onStart, &l);
		signal_handler_disconnect(sh, "stop", onStop, &l);
		signal_handler_disconnect(sh, "reconnect", onReconnect, &l);
		signal_handler_disconnect(sh, "reconnect_success", onReconnected, &l);
		if (force && obs_output_active(l.output))
			obs_output_force_stop(l.output);
		obs_output_release(l.output);
		l.output = nullptr;
	}
	obs_service_release(l.service);
	l.service = nullptr;
	if (l.ownEncoders) {
		obs_encoder_release(l.venc);
		obs_encoder_release(l.aenc);
	}
	l.venc = l.aenc = nullptr;
}

void Multistream::finish(const QString &id, int code, const QString &lastError)
{
	auto it = links_.find(id);
	if (it == links_.end())
		return;
	releaseLink(*it->second, false);
	links_.erase(it);
	const Destination *d = find(id);
	if (code == OBS_OUTPUT_SUCCESS) {
		setState(id, LinkState::Offline);
		obs_log(LOG_INFO, "[%s] stopped", d ? d->name.toUtf8().constData() : "?");
	} else {
		QString msg = outputErrorText(code);
		if (!lastError.isEmpty())
			msg += QStringLiteral(": ") + lastError;
		setState(id, LinkState::Error, msg);
		obs_log(LOG_WARNING, "[%s] stopped with error: %s", d ? d->name.toUtf8().constData() : "?",
			msg.toUtf8().constData());
	}
}

// Output signals arrive on OBS's output threads; hop to the UI thread by id.
void Multistream::onStart(void *data, calldata_t *)
{
	QString id = static_cast<Link *>(data)->id;
	QMetaObject::invokeMethod(
		&instance(), [id]() { instance().setState(id, LinkState::Live); }, Qt::QueuedConnection);
}

void Multistream::onStop(void *data, calldata_t *cd)
{
	auto *l = static_cast<Link *>(data);
	QString id = l->id;
	int code = static_cast<int>(calldata_int(cd, "code"));
	const char *err = l->output ? obs_output_get_last_error(l->output) : nullptr;
	QString lastError = err ? QString::fromUtf8(err) : QString();
	QMetaObject::invokeMethod(
		&instance(), [id, code, lastError]() { instance().finish(id, code, lastError); }, Qt::QueuedConnection);
}

void Multistream::onReconnect(void *data, calldata_t *)
{
	QString id = static_cast<Link *>(data)->id;
	QMetaObject::invokeMethod(
		&instance(), [id]() { instance().setState(id, LinkState::Reconnecting); }, Qt::QueuedConnection);
}

void Multistream::onReconnected(void *data, calldata_t *)
{
	QString id = static_cast<Link *>(data)->id;
	QMetaObject::invokeMethod(
		&instance(), [id]() { instance().setState(id, LinkState::Live); }, Qt::QueuedConnection);
}

void Multistream::updateStats()
{
	qint64 now = QDateTime::currentMSecsSinceEpoch();
	for (auto &kv : links_) {
		Link &l = *kv.second;
		LinkStatus &st = status_[kv.first];
		if (st.state != LinkState::Live)
			continue;
		uint64_t bytes = obs_output_get_total_bytes(l.output);
		if (l.lastSampleMs > 0 && now > l.lastSampleMs && bytes >= l.lastBytes) {
			double secs = (now - l.lastSampleMs) / 1000.0;
			double kbps = (bytes - l.lastBytes) * 8.0 / 1000.0 / secs;
			st.kbps = st.kbps <= 0 ? kbps : st.kbps * 0.6 + kbps * 0.4;
		}
		l.lastBytes = bytes;
		l.lastSampleMs = now;
		st.droppedFrames = obs_output_get_frames_dropped(l.output);
		st.totalFrames = obs_output_get_total_frames(l.output);
		emit statusChanged(kv.first);
	}
}

} // namespace ms
