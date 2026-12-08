// Multistream Scheduler for OBS — small UI helpers.
#pragma once

#include <QLabel>
#include <QPalette>

namespace ms {

// Dimmed secondary text that stays readable on both light and dark OBS themes.
inline void makeMuted(QLabel *label, bool small = false)
{
	QPalette p = label->palette();
	QColor c = p.color(QPalette::WindowText);
	c.setAlphaF(0.6f);
	p.setColor(QPalette::WindowText, c);
	label->setPalette(p);
	if (small) {
		QFont f = label->font();
		f.setPointSizeF(f.pointSizeF() * 0.9);
		label->setFont(f);
	}
}

} // namespace ms
