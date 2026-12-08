// Multistream Scheduler for OBS — add / edit a destination.
#pragma once

#include "destinations.hpp"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QWidget;

namespace ms {

class DestinationDialog : public QDialog {
	Q_OBJECT
public:
	DestinationDialog(const Destination &d, QWidget *parent = nullptr);
	Destination result() const;

private:
	void onPlatformChanged();
	void updateEncoderUi();
	void validate();

	Destination d_;
	QLineEdit *name_ = nullptr;
	QComboBox *platform_ = nullptr;
	QLabel *help_ = nullptr;
	QLineEdit *server_ = nullptr;
	QLineEdit *key_ = nullptr;
	QCheckBox *followMain_ = nullptr;
	QRadioButton *shared_ = nullptr;
	QRadioButton *own_ = nullptr;
	QWidget *ownBox_ = nullptr;
	QComboBox *encoder_ = nullptr;
	QSpinBox *vbitrate_ = nullptr;
	QComboBox *resolution_ = nullptr;
	QComboBox *abitrate_ = nullptr;
	QPushButton *ok_ = nullptr;
	QString lastPresetServer_;
};

} // namespace ms
