/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_peer_time.h"

#include "base/timer.h"
#include "data/data_peer.h"
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_account.h"
#include "zengram/zengram_cities.h"
#include "zengram/zengram_settings.h"

#include <QtCore/QDateTime>
#include <QtCore/QTimeZone>

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Zengram {
namespace {

constexpr auto kShownCities = 7;
constexpr auto kMinute = crl::time(60 * 1000);

const auto kPeerCities = u"peer_cities"_q;

// A saved value is an English name of a city or an offset, "UTC+3".
struct Place {
	QString name;
	QTimeZone zone;
};

[[nodiscard]] QString CityName(const City &city) {
	return Tr(city.english, city.russian);
}

[[nodiscard]] std::optional<Place> ParsePlace(const QString &saved) {
	if (saved.isEmpty()) {
		return std::nullopt;
	} else if (const auto offset = ParseOffset(saved)) {
		return Place{ FormatOffset(*offset), QTimeZone(*offset) };
	} else if (const auto city = CityByName(saved)) {
		auto zone = CityZone(*city);
		if (zone.isValid()) {
			return Place{ CityName(*city), std::move(zone) };
		}
	}
	return std::nullopt;
}

[[nodiscard]] QString TimeIn(const QTimeZone &zone) {
	return QLocale().toString(
		QDateTime::currentDateTimeUtc().toTimeZone(zone).time(),
		QLocale::ShortFormat);
}

[[nodiscard]] QString Saved(not_null<PeerData*> peer) {
	return Text(
		&peer->session(),
		kPeerCities,
		QString::number(peer->id.value));
}

[[nodiscard]] std::optional<Place> PlaceOf(not_null<PeerData*> peer) {
	if (!Enabled(Option::PeerTime) || !peer->isUser()) {
		return std::nullopt;
	}
	const auto saved = Saved(peer);
	if (saved.isEmpty()) {
		return std::nullopt;
	}
	// This is called while painting and creating a time zone is slow.
	static auto zones = base::flat_map<QString, QTimeZone>();
	const auto i = zones.find(saved);
	if (i != end(zones)) {
		const auto city = CityByName(saved);
		return Place{ city ? CityName(*city) : saved, i->second };
	}
	auto result = ParsePlace(saved);
	if (result) {
		zones.emplace(saved, result->zone);
	}
	return result;
}

class MinuteTicker final {
public:
	MinuteTicker() : _timer([=] {
		_ticks.fire({});
		schedule();
	}) {
		schedule();
	}

	[[nodiscard]] rpl::producer<> ticks() const {
		return _ticks.events();
	}

private:
	void schedule() {
		// Right after the next minute begins.
		const auto passed = QDateTime::currentMSecsSinceEpoch() % kMinute;
		_timer.callOnce(kMinute - passed + 50);
	}

	base::Timer _timer;
	rpl::event_stream<> _ticks;

};

[[nodiscard]] rpl::producer<> MinuteTicks() {
	static const auto ticker = new MinuteTicker(); // Lives till the exit.
	return ticker->ticks();
}

void CityBox(not_null<Ui::GenericBox*> box, not_null<UserData*> user) {
	const auto session = &user->session();
	const auto key = QString::number(user->id.value);
	const auto save = [=](const QString &value) {
		SetText(session, kPeerCities, key, value);
		box->closeBox();
	};
	const auto current = ParsePlace(Saved(user));

	box->setTitle(rpl::single(
		Tr("City of %1", "Город: %1").arg(user->shortName())));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Tr("City or UTC+3", "Город или UTC+3"))));
	const auto list = box->verticalLayout()->add(
		object_ptr<Ui::VerticalLayout>(box->verticalLayout()));

	struct State {
		QString first;
	};
	const auto state = box->lifetime().make_state<State>();
	const auto refresh = [=] {
		list->clear();
		state->first = QString();
		auto count = 0;
		const auto add = [&](
				const QString &name,
				const QTimeZone &zone,
				const QString &value) {
			if (!count++) {
				state->first = value;
			}
			Settings::AddButtonWithLabel(
				list,
				rpl::single(name),
				rpl::single(TimeIn(zone)),
				st::settingsButtonNoIcon
			)->setClickedCallback([=] {
				save(value);
			});
		};
		const auto query = field->getLastText().trimmed();
		if (const auto offset = ParseOffset(query)) {
			const auto name = FormatOffset(*offset);
			add(name, QTimeZone(*offset), name);
		} else {
			for (const auto city : FindCities(query, kShownCities)) {
				const auto zone = CityZone(*city);
				if (zone.isValid()) {
					add(
						CityName(*city),
						zone,
						QString::fromUtf8(city->english));
				}
			}
		}
		// Keep the height of the box while typing.
		const auto &st = st::settingsButtonNoIcon;
		const auto height = st.padding.top()
			+ st.height
			+ st.padding.bottom();
		if (count < kShownCities) {
			list->add(object_ptr<Ui::FixedHeightWidget>(
				list,
				(kShownCities - count) * height));
		}
		list->resizeToWidth(box->width());
	};
	refresh();
	field->changes() | rpl::on_next(refresh, field->lifetime());
	field->submits() | rpl::on_next([=] {
		if (field->getLastText().trimmed().isEmpty()
			|| state->first.isEmpty()) {
			field->showError();
		} else {
			save(state->first);
		}
	}, field->lifetime());

	Ui::AddDividerText(box->verticalLayout(), rpl::single(current
		? Tr("Now: %1.", "Сейчас: %1.").arg(current->name)
		: Tr(
			"If the city isn't in the list, choose a big one nearby.",
			"Если города нет в списке, выберите крупный рядом.")));
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	if (current) {
		box->addLeftButton(
			rpl::single(Tr("Remove", "Убрать")),
			[=] { save(QString()); },
			st::attentionBoxButton);
	}
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

} // namespace

QString PeerTimeText(not_null<PeerData*> peer) {
	const auto place = PlaceOf(peer);
	return place ? TimeIn(place->zone) : QString();
}

rpl::producer<> PeerTimeUpdates(not_null<Main::Session*> session) {
	return rpl::merge(
		MinuteTicks() | rpl::filter([] {
			return Enabled(Option::PeerTime);
		}),
		EnabledValue(Option::PeerTime) | rpl::skip(1) | rpl::to_empty,
		ListChanges(session, kPeerCities));
}

rpl::producer<QString> PeerTimeValue(not_null<PeerData*> peer) {
	return rpl::single(
		rpl::empty
	) | rpl::then(PeerTimeUpdates(
		&peer->session()
	)) | rpl::map([=] {
		const auto place = PlaceOf(peer);
		return place
			? Tr("Local time: %1, %2", "Местное время: %1, %2").arg(
				TimeIn(place->zone),
				place->name)
			: QString();
	}) | rpl::distinct_until_changed();
}

void AddPeerTimeAction(
		not_null<UserData*> user,
		not_null<Window::SessionController*> controller,
		const Ui::Menu::MenuCallback &addAction) {
	if (!Enabled(Option::PeerTime)) {
		return;
	}
	const auto place = PlaceOf(user);
	addAction(
		(place
			? Tr("City: %1", "Город: %1").arg(place->name)
			: Tr("Set city and local time", "Указать город и время")),
		[=] { controller->show(Box(CityBox, user)); },
		&st::menuIconReschedule);
}

} // namespace Zengram
