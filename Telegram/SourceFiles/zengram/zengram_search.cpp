/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_search.h"

#include "base/unixtime.h"
#include "boxes/peer_list_controllers.h"
#include "data/data_peer.h"
#include "lang/lang_keys.h"
#include "data/data_thread.h"
#include "main/main_session.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_settings.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Zengram {
namespace {

struct State {
	SearchFilters filters;
	base::weak_ptr<Main::Session> fromSession; // Owner of filters.from.
	rpl::event_stream<> changes;
};

[[nodiscard]] State &Instance() {
	static auto result = State();
	return result;
}

// The sender belongs to an account and is destroyed on its log out.
[[nodiscard]] SearchFilters Filters() {
	auto &state = Instance();
	if (state.filters.from && !state.fromSession) {
		state.filters.from = nullptr;
	}
	return state.filters;
}

void Set(SearchFilters filters) {
	auto &state = Instance();
	state.fromSession = filters.from
		? base::make_weak(&filters.from->session())
		: nullptr;
	if (state.filters != filters) {
		state.filters = filters;
		state.changes.fire({});
	}
}

[[nodiscard]] QString TypeLabel(SearchType type) {
	switch (type) {
	case SearchType::All: return Tr("Any type", "Любой тип");
	case SearchType::Links: return Tr("Links", "Ссылки");
	case SearchType::Files: return Tr("Files", "Файлы");
	case SearchType::Voice: return Tr("Voice messages", "Голосовые");
	case SearchType::Media: return Tr("Photos and videos", "Фото и видео");
	case SearchType::Music: return Tr("Music", "Музыка");
	}
	Unexpected("Zengram::SearchType.");
}

[[nodiscard]] QString PeriodLabel(SearchPeriod period) {
	switch (period) {
	case SearchPeriod::Any: return Tr("Any time", "За всё время");
	case SearchPeriod::Day: return Tr("Last 24 hours", "За сутки");
	case SearchPeriod::Week: return Tr("Last week", "За неделю");
	case SearchPeriod::Month: return Tr("Last month", "За месяц");
	case SearchPeriod::Year: return Tr("Last year", "За год");
	}
	Unexpected("Zengram::SearchPeriod.");
}

void ChooseSender(not_null<Window::SessionController*> controller) {
	const auto session = &controller->session();
	const auto weak = std::make_shared<base::weak_qptr<Ui::BoxContent>>();
	auto chosen = [=](not_null<Data::Thread*> thread) {
		auto filters = Filters();
		filters.from = thread->peer();
		Set(filters);
		if (const auto strong = weak->get()) {
			strong->closeBox();
		}
	};
	auto filter = [](not_null<Data::Thread*> thread) {
		const auto user = thread->peer()->asUser();
		return user && !thread->asTopic() && !thread->asSublist();
	};
	auto initBox = [](not_null<PeerListBox*> box) {
		box->setTitle(rpl::single(Tr("Messages from", "Сообщения от")));
		box->addButton(tr::lng_cancel(), [box] {
			box->closeBox();
		});
	};
	*weak = controller->show(Box<PeerListBox>(
		std::make_unique<ChooseRecipientBoxController>(ChooseRecipientArgs{
			.session = session,
			.callback = std::move(chosen),
			.filter = std::move(filter),
		}),
		std::move(initBox)));
}

} // namespace

SearchFilters CurrentSearchFilters(not_null<Main::Session*> session) {
	if (!Enabled(Option::SearchFilters)) {
		return {};
	}
	auto result = Filters();
	if (result.from && &result.from->session() != session) {
		result.from = nullptr;
	}
	return result;
}

bool SearchFiltersActive(not_null<Main::Session*> session) {
	return CurrentSearchFilters(session) != SearchFilters();
}

rpl::producer<> SearchFiltersChanges() {
	return rpl::merge(
		Instance().changes.events(),
		EnabledValue(Option::SearchFilters) | rpl::skip(1) | rpl::to_empty);
}

void ResetSearchFilters() {
	Set({});
}

MTPMessagesFilter SearchFilterMTP(SearchType type) {
	switch (type) {
	case SearchType::All: return MTP_inputMessagesFilterEmpty();
	case SearchType::Links: return MTP_inputMessagesFilterUrl();
	case SearchType::Files: return MTP_inputMessagesFilterDocument();
	case SearchType::Voice: return MTP_inputMessagesFilterRoundVoice();
	case SearchType::Media: return MTP_inputMessagesFilterPhotoVideo();
	case SearchType::Music: return MTP_inputMessagesFilterMusic();
	}
	Unexpected("Zengram::SearchType.");
}

TimeId SearchMinDate(SearchPeriod period) {
	constexpr auto kDay = TimeId(24 * 60 * 60);
	const auto now = base::unixtime::now();
	switch (period) {
	case SearchPeriod::Any: return 0;
	case SearchPeriod::Day: return now - kDay;
	case SearchPeriod::Week: return now - 7 * kDay;
	case SearchPeriod::Month: return now - 31 * kDay;
	case SearchPeriod::Year: return now - 366 * kDay;
	}
	Unexpected("Zengram::SearchPeriod.");
}

QString SearchFiltersLabel(not_null<Main::Session*> session) {
	const auto filters = CurrentSearchFilters(session);
	auto parts = QStringList();
	if (filters.type != SearchType::All) {
		parts.push_back(TypeLabel(filters.type));
	}
	if (filters.period != SearchPeriod::Any) {
		parts.push_back(PeriodLabel(filters.period));
	}
	if (filters.from) {
		parts.push_back(filters.from->shortName());
	}
	return parts.join(u" \xB7 "_q);
}

void FillSearchFiltersMenu(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller) {
	if (!Enabled(Option::SearchFilters)) {
		return;
	}
	const auto current = CurrentSearchFilters(&controller->session());
	const auto check = [](bool checked) {
		return checked ? &st::mediaPlayerMenuCheck : nullptr;
	};
	menu->addSeparator();

	auto types = std::make_unique<Ui::PopupMenu>(menu, menu->st());
	for (const auto type : {
		SearchType::All,
		SearchType::Links,
		SearchType::Files,
		SearchType::Voice,
		SearchType::Media,
		SearchType::Music,
	}) {
		types->addAction(TypeLabel(type), [=] {
			auto filters = Filters();
			filters.type = type;
			Set(filters);
		}, check(current.type == type));
	}
	menu->addAction(
		Tr("Type: ", "Тип: ") + TypeLabel(current.type),
		std::move(types),
		&st::menuIconFile);

	auto periods = std::make_unique<Ui::PopupMenu>(menu, menu->st());
	for (const auto period : {
		SearchPeriod::Any,
		SearchPeriod::Day,
		SearchPeriod::Week,
		SearchPeriod::Month,
		SearchPeriod::Year,
	}) {
		periods->addAction(PeriodLabel(period), [=] {
			auto filters = Filters();
			filters.period = period;
			Set(filters);
		}, check(current.period == period));
	}
	menu->addAction(
		Tr("Date: ", "Дата: ") + PeriodLabel(current.period),
		std::move(periods),
		&st::menuIconSchedule);

	if (current.from) {
		menu->addAction(
			Tr("Any sender (now: ", "От любого (сейчас: ")
				+ current.from->shortName()
				+ ')',
			[=] {
				auto filters = Filters();
				filters.from = nullptr;
				Set(filters);
			},
			&st::menuIconProfile);
	} else {
		menu->addAction(
			Tr("From a person...", "От человека…"),
			[=] { ChooseSender(controller); },
			&st::menuIconProfile);
	}
	if (current != SearchFilters()) {
		menu->addAction(
			Tr("Reset filters", "Сбросить фильтры"),
			[] { ResetSearchFilters(); },
			&st::menuIconCancel);
	}
}

} // namespace Zengram
