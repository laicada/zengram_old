/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/effects/animations.h"

class HistoryItem;

namespace Zengram {

// ZEN theme only: circles on the water under new incoming messages.
class MessageRings final {
public:
	// The callback gives the bubble rect in the parent coordinates.
	MessageRings(
		not_null<QWidget*> parent,
		Fn<std::optional<QRect>(FullMsgId)> bubble);

	void start(not_null<const HistoryItem*> item);
	void paint(QPainter &p, QRect clip);

private:
	struct Ring {
		FullMsgId id;
		crl::time started = 0;
	};

	bool step(crl::time now);

	const not_null<QWidget*> _parent;
	const Fn<std::optional<QRect>(FullMsgId)> _bubble;
	std::vector<Ring> _rings;
	QRect _updated;
	Ui::Animations::Basic _animation;

};

} // namespace Zengram
