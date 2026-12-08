// Multistream Scheduler for OBS — add / edit a destination.
#include "destination-dialog.hpp"
#include "ui-util.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

namespace ms {

DestinationDialog::DestinationDialog(const Destination &d, QWidget *parent) : QDialog(parent), d_(d)
{
	setWindowTitle(d.name.isEmpty() ? QStringLiteral("Add destination") : QStringLiteral("Edit destination"));
	setMinimumWidth(520);
	auto *root = new QVBoxLayout(this);

	auto *form = new QFormLayout();
	platform_ = new QComboBox(this);
	for (const auto &p : platformPresets())
		platform_->addItem(QString::fromUtf8(p.label), QString::fromUtf8(p.key));
	int pi = platform_->findData(d.platform);
	platform_->setCurrentIndex(pi >= 0 ? pi : platform_->count() - 1);
	form->addRow(QStringLiteral("Platform"), platform_);

	name_ = new QLineEdit(d.name, this);
	name_->setPlaceholderText(QStringLiteral("e.g. YouTube – Main channel"));
	form->addRow(QStringLiteral("Name"), name_);

	server_ = new QLineEdit(d.server, this);
	server_->setPlaceholderText(QStringLiteral("rtmp://…  rtmps://…  or  srt://…"));
	form->addRow(QStringLiteral("Server URL"), server_);

	auto *keyRow = new QHBoxLayout();
	key_ = new QLineEdit(d.streamKey, this);
	key_->setEchoMode(QLineEdit::Password);
	key_->setPlaceholderText(QStringLiteral("Stream key"));
	auto *show = new QToolButton(this);
	show->setText(QStringLiteral("Show"));
	show->setCheckable(true);
	connect(show, &QToolButton::toggled, this, [this, show](bool on) {
		key_->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
		show->setText(on ? QStringLiteral("Hide") : QStringLiteral("Show"));
	});
	keyRow->addWidget(key_, 1);
	keyRow->addWidget(show);
	form->addRow(QStringLiteral("Stream key"), keyRow);

	help_ = new QLabel(this);
	help_->setWordWrap(true);
	makeMuted(help_);
	form->addRow(QString(), help_);
	root->addLayout(form);

	followMain_ = new QCheckBox(QStringLiteral("Go live automatically when I press Start Streaming in OBS"), this);
	followMain_->setChecked(d.followMain);
	root->addWidget(followMain_);

	// Encoding
	auto *encBox = new QGroupBox(QStringLiteral("Encoding"), this);
	auto *encLay = new QVBoxLayout(encBox);
	shared_ = new QRadioButton(QStringLiteral("Same as the main OBS stream (recommended – no extra CPU/GPU)"),
				   encBox);
	own_ = new QRadioButton(
		QStringLiteral("Its own encoder (different quality, or stream without the main OBS stream)"), encBox);
	(d.ownEncoder ? own_ : shared_)->setChecked(true);
	encLay->addWidget(shared_);
	encLay->addWidget(own_);

	ownBox_ = new QWidget(encBox);
	auto *ownForm = new QFormLayout(ownBox_);
	ownForm->setContentsMargins(24, 0, 0, 0);
	encoder_ = new QComboBox(ownBox_);
	for (const auto &e : availableVideoEncoders())
		encoder_->addItem(e.name, e.id);
	int ei = encoder_->findData(d.videoEncoder);
	if (ei >= 0)
		encoder_->setCurrentIndex(ei);
	ownForm->addRow(QStringLiteral("Video encoder"), encoder_);

	vbitrate_ = new QSpinBox(ownBox_);
	vbitrate_->setRange(500, 51000);
	vbitrate_->setSingleStep(500);
	vbitrate_->setSuffix(QStringLiteral(" Kbps"));
	vbitrate_->setValue(d.videoBitrate);
	ownForm->addRow(QStringLiteral("Video bitrate"), vbitrate_);

	resolution_ = new QComboBox(ownBox_);
	resolution_->addItem(QStringLiteral("Same as OBS output"), 0);
	for (int h : {1080, 720, 540, 480, 360})
		resolution_->addItem(QStringLiteral("%1p").arg(h), h);
	int ri = resolution_->findData(d.outputHeight);
	resolution_->setCurrentIndex(ri >= 0 ? ri : 0);
	ownForm->addRow(QStringLiteral("Resolution"), resolution_);

	abitrate_ = new QComboBox(ownBox_);
	for (int b : {96, 128, 160, 192, 256, 320})
		abitrate_->addItem(QStringLiteral("%1 Kbps").arg(b), b);
	int ai = abitrate_->findData(d.audioBitrate);
	abitrate_->setCurrentIndex(ai >= 0 ? ai : 2);
	ownForm->addRow(QStringLiteral("Audio bitrate"), abitrate_);
	encLay->addWidget(ownBox_);
	root->addWidget(encBox);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	ok_ = buttons->button(QDialogButtonBox::Ok);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	root->addWidget(buttons);

	if (const PlatformPreset *p = findPreset(platform_->currentData().toString()))
		lastPresetServer_ = QString::fromUtf8(p->server);
	connect(platform_, &QComboBox::currentIndexChanged, this, &DestinationDialog::onPlatformChanged);
	connect(shared_, &QRadioButton::toggled, this, &DestinationDialog::updateEncoderUi);
	connect(name_, &QLineEdit::textChanged, this, &DestinationDialog::validate);
	connect(server_, &QLineEdit::textChanged, this, &DestinationDialog::validate);

	if (d.name.isEmpty())
		onPlatformChanged();
	else if (const PlatformPreset *p = findPreset(d.platform))
		help_->setText(QString::fromUtf8(p->keyHelp));
	updateEncoderUi();
	validate();
}

void DestinationDialog::onPlatformChanged()
{
	const PlatformPreset *p = findPreset(platform_->currentData().toString());
	if (!p)
		return;
	help_->setText(QString::fromUtf8(p->keyHelp));
	// Replace the server only if the user hasn't typed their own.
	QString cur = server_->text().trimmed();
	if (cur.isEmpty() || cur == lastPresetServer_)
		server_->setText(QString::fromUtf8(p->server));
	lastPresetServer_ = QString::fromUtf8(p->server);
	// Same for the name.
	bool nameIsPreset = name_->text().isEmpty();
	for (const auto &pp : platformPresets())
		if (name_->text() == QString::fromUtf8(pp.label))
			nameIsPreset = true;
	if (nameIsPreset && QLatin1String(p->key) != QLatin1String("custom"))
		name_->setText(QString::fromUtf8(p->label));
}

void DestinationDialog::updateEncoderUi()
{
	ownBox_->setEnabled(own_->isChecked());
}

void DestinationDialog::validate()
{
	ok_->setEnabled(!name_->text().trimmed().isEmpty() && !server_->text().trimmed().isEmpty());
}

Destination DestinationDialog::result() const
{
	Destination d = d_;
	d.name = name_->text().trimmed();
	d.platform = platform_->currentData().toString();
	d.server = server_->text().trimmed();
	d.streamKey = key_->text().trimmed();
	d.followMain = followMain_->isChecked();
	d.ownEncoder = own_->isChecked();
	d.videoEncoder = encoder_->currentData().toString();
	d.videoBitrate = vbitrate_->value();
	d.outputHeight = resolution_->currentData().toInt();
	d.audioBitrate = abitrate_->currentData().toInt();
	return d;
}

} // namespace ms
