/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_garland.h"

#include "base/timer.h"
#include "ui/power_saving.h"
#include "ui/rp_widget.h"
#include "zengram/zengram_look.h"
#include "zengram/zengram_water.h"

#include "styles/palette.h"

namespace Zengram {
namespace {

constexpr auto kFrameDelay = crl::time(132);

[[nodiscard]] rpl::producer<> Ticks() {
	static auto ticks = rpl::event_stream<>();
	[[maybe_unused]] static const auto timer = [] {
		const auto result = new base::Timer([] {
			if (Look::WinterGarlands()
				&& !PowerSaving::On(PowerSaving::kChatBackground)) {
				ticks.fire({});
			}
		});
		result->callEach(kFrameDelay);
		return result;
	}();
	return ticks.events();
}

} // namespace

void AddGarland(not_null<Ui::RpWidget*> parent, int sag) {
	const auto raw = Ui::CreateChild<Ui::RpWidget>(parent.get());
	const auto scaled = style::ConvertScale(sag);
	raw->setAttribute(Qt::WA_TransparentForMouseEvents);
	parent->widthValue(
	) | rpl::on_next([=](int width) {
		raw->setGeometry(0, 0, width, Water::GarlandHeight(scaled));
	}, raw->lifetime());
	raw->paintRequest(
	) | rpl::on_next([=] {
		if (!Look::WinterGarlands()) {
			return;
		}
		auto p = QPainter(raw);
		Water::PaintGarland(
			p,
			raw->width(),
			scaled,
			st::windowActiveTextFg->c,
			(PowerSaving::On(PowerSaving::kChatBackground)
				? 0.
				: (crl::now() / 1000.)));
	}, raw->lifetime());
	Ticks(
	) | rpl::filter([=] {
		return raw->isVisible() && raw->isActiveWindow();
	}) | rpl::on_next([=] {
		raw->update();
	}, raw->lifetime());
	Look::Changes(
	) | rpl::on_next([=] {
		raw->update();
	}, raw->lifetime());
	raw->show();
	raw->raise();
}

} // namespace Zengram
