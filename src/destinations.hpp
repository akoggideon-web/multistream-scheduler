// Multistream Scheduler for OBS — extra stream destinations (YouTube, Facebook, Twitch, ...).
#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <vector>

struct obs_output;
struct obs_service;
struct obs_encoder;
struct calldata;

namespace ms {

struct PlatformPreset {
	const char *key;
	const char *label;
	const char *server; // empty = the platform gives each stream its own server URL
	const char *keyHelp;
};
const std::vector<PlatformPreset> &platformPresets();
const PlatformPreset *findPreset(const QString &key);

struct Destination {
	QString id;
	QString name;
	QString platform = QStringLiteral("custom");
	QString server;
	QString streamKey;
	bool enabled = true;
	bool followMain = true; // go live whenever OBS starts streaming, stop when it stops

	// Encoding: by default reuse the main stream's encoder (no extra CPU/GPU load).
	bool ownEncoder = false;
	QString videoEncoder; // encoder type id, e.g. obs_x264, jim_nvenc
	int videoBitrate = 6000;
	int outputHeight = 0; // 0 = same as the OBS output resolution
	int audioBitrate = 160;

	QJsonObject toJson() const;
	static Destination fromJson(const QJsonObject &o);
};

enum class LinkState { Offline, Starting, Live, Reconnecting, Stopping, Error };

struct LinkStatus {
	LinkState state = LinkState::Offline;
	QString message; // last error / reason it stopped
	QDateTime liveSince;
	double kbps = 0.0;
	int droppedFrames = 0;
	int totalFrames = 0;
};

struct EncoderChoice {
	QString id;
	QString name;
};
// H.264 video encoders available in this OBS, best (hardware) first.
std::vector<EncoderChoice> availableVideoEncoders();

class Multistream : public QObject {
	Q_OBJECT
public:
	static Multistream &instance();
	~Multistream() override;

	void load(const QString &configDir);
	void save() const;

	const std::vector<Destination> &destinations() const { return dests_; }
	const Destination *find(const QString &id) const;
	void upsert(const Destination &d);
	void remove(const QString &id);
	void move(const QString &id, int delta);

	// Returns an empty string on success, otherwise a reason it could not start.
	QString start(const QString &id);
	void stop(const QString &id);
	void startAll(); // every enabled destination
	void stopAll();
	bool anyActive() const;
	LinkStatus status(const QString &id) const;

	// Called from the scheduler: go live with these once the main stream is up.
	void startWithMain(const QStringList &ids);

	// OBS frontend hooks.
	void onMainStreamStarted();
	void onMainStreamStopping();
	void shutdown();

	void updateStats(); // once a second from the UI

signals:
	void listChanged();
	void statusChanged(const QString &id);

private:
	struct Link;
	Multistream() = default;
	void finish(const QString &id, int code, const QString &lastError);
	void setState(const QString &id, LinkState s, const QString &msg = QString());
	static void onStart(void *data, ::calldata *cd);
	static void onStop(void *data, ::calldata *cd);
	static void onReconnect(void *data, ::calldata *cd);
	static void onReconnected(void *data, ::calldata *cd);
	void releaseLink(Link &l, bool force);

	QString path_;
	std::vector<Destination> dests_;
	std::map<QString, std::unique_ptr<Link>> links_;
	std::map<QString, LinkStatus> status_;
	QSet<QString> pendingWithMain_;
};

QString stateText(const LinkStatus &s);

} // namespace ms
