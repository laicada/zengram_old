/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_message_rings.h"

#include "history/history_item.h"
#include "ui/power_saving.h"
#include "zengram/zengram_look.h"
#include "zengram/zengram_water.h"

#include "styles/palette.h"

namespace Zengram {
namespace {

constexpr auto kRingDuration = crl::time(3500);
constexpr auto kRingMinInterval = crl::time(500);

} // namespace

MessageRings::MessageRings(
	not_null<QWidget*> parent,
	Fn<std::optional<QRect>(FullMsgId)> bubble)
: _parent(parent)
, _bubble(std::move(bubble))
, _animation([=](crl::time now) { return step(now); }) {
}

void MessageRings::start(not_null<const HistoryItem*> item) {
	if (!Look::ZenEffect(Look::Zen::MessageRing)
		|| PowerSaving::On(PowerSaving::kChatBackground)
		|| anim::Disabled()
		|| !item->isRegular()
		|| item->out()
		|| item->isService()) {
		return;
	}
	const auto now = crl::now();
	if (!_rings.empty() && now - _rings.back().started < kRingMinInterval) {
		return;
	}
	_rings.push_back({ .id = item->fullId(), .started = now });
	if (!_animation.animating()) {
		_animation.start();
	}
}

void MessageRings::paint(QPainter &p, QRect clip) {
	if (_rings.empty()) {
		return;
	}
	const auto now = crl::now();
	p.save();
	p.setClipRect(clip, Qt::IntersectClip);
	for (const auto &ring : _rings) {
		if (const auto bubble = _bubble(ring.id)) {
			Water::PaintRing(
				p,
				*bubble,
				st::windowActiveTextFg->c,
				(now - ring.started) / float64(kRingDuration));
		}
	}
	p.restore();
}

bool MessageRings::step(crl::time now) {
	_rings.erase(ranges::remove_if(_rings, [&](const Ring &ring) {
		return (now - ring.started >= kRingDuration);
	}), end(_rings));

	auto area = QRect();
	for (const auto &ring : _rings) {
		if (const auto bubble = _bubble(ring.id)) {
			area = area.united(Water::RingRect(*bubble));
		}
	}
	_parent->update(area.united(base::take(_updated)));
	_updated = area;
	return !_rings.empty();
}

} // namespace Zengram
