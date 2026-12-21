/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_send.h"

#include "base/call_delayed.h"
#include "core/application.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "ui/layers/show.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/menu/menu_action.h"
#include "ui/widgets/menu/menu_separator.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_controller.h"
#include "zengram/zengram_settings.h"

#include "styles/style_menu_icons.h"

namespace Zengram {
namespace {

constexpr auto kUndoDelay = crl::time(5000);

struct Pending {
	uint64 randomId = 0;
	base::weak_ptr<Main::Session> session;
	Fn<void()> send;
};

struct State {
	std::vector<Pending> pending;
	base::flat_set<uint64> delayed;
	base::weak_ptr<Ui::Toast::Instance> toast;
};

[[nodiscard]] State &Instance() {
	static auto result = State();
	return result;
}

void HideToastIfDone();

void Fire(uint64 randomId) {
	auto &state = Instance();
	const auto i = ranges::find(state.pending, randomId, &Pending::randomId);
	if (i == end(state.pending)) {
		return;
	}
	auto pending = std::move(*i);
	state.pending.erase(i);
	if (pending.session) {
		pending.send();
	}
	HideToastIfDone();
}

[[nodiscard]] HistoryItem *LookupItem(const Pending &pending) {
	const auto session = pending.session.get();
	if (!session) {
		return nullptr;
	}
	const auto owner = &session->data();
	const auto id = owner->messageIdByRandomId(pending.randomId);
	return id ? owner->message(id) : nullptr;
}

void HideToastIfDone() {
	auto &state = Instance();
	if (!state.pending.empty()) {
		return;
	} else if (const auto toast = state.toast.get()) {
		toast->hideAnimated();
	}
}

void Cancel(uint64 randomId) {
	auto &state = Instance();
	const auto i = ranges::find(state.pending, randomId, &Pending::randomId);
	if (i == end(state.pending)) {
		return;
	}
	const auto pending = std::move(*i);
	state.pending.erase(i);
	if (const auto item = LookupItem(pending)) {
		item->destroy();
	}
	HideToastIfDone();
}

void CancelAll() {
	auto &state = Instance();
	auto list = base::take(state.pending);
	for (const auto &pending : list) {
		if (const auto item = LookupItem(pending)) {
			item->destroy();
		}
	}
	HideToastIfDone();
}

void ShowUndoToast() {
	const auto window = Core::App().activePrimaryWindow();
	if (!window) {
		return;
	}
	auto &state = Instance();
	if (const auto toast = state.toast.get()) {
		toast->hideAnimated();
	}
	auto text = TextWithEntities{
		Tr("Sending in 5 seconds. ", "Отправка через 5 секунд. "),
	}.append(Ui::Text::Link(Tr("Undo", "Отменить")));
	state.toast = window->uiShow()->showToast({
		.text = std::move(text),
		.filter = [](const ClickHandlerPtr &, Qt::MouseButton) {
			CancelAll();
			return false;
		},
		.duration = kUndoDelay,
	});
}

} // namespace

bool DelaySend(
		not_null<History*> history,
		uint64 randomId,
		Fn<void()> send) {
	auto &state = Instance();
	if (!Enabled(Option::UndoSend)
		|| !randomId
		|| !state.delayed.emplace(randomId).second) {
		return false;
	}
	const auto session = &history->session();
	state.pending.push_back({
		.randomId = randomId,
		.session = base::make_weak(session),
		.send = std::move(send),
	});
	base::call_delayed(kUndoDelay, session, [=] {
		Fire(randomId);
	});
	ShowUndoToast();
	return true;
}

} // namespace Zengram

namespace Zengram {

void InsertUndoSendActions(
		not_null<Ui::PopupMenu*> menu,
		HistoryItem *item) {
	if (!item) {
		return;
	}
	auto &state = Instance();
	const auto itemId = item->fullId();
	const auto session = &item->history()->session();
	const auto i = ranges::find_if(state.pending, [&](const Pending &p) {
		return (p.session.get() == session)
			&& (session->data().messageIdByRandomId(p.randomId) == itemId);
	});
	if (i == end(state.pending)) {
		return;
	}
	const auto randomId = i->randomId;
	const auto count = int(state.pending.size());
	auto position = 0;
	const auto insert = [&](const QString &text, Fn<void()> callback) {
		menu->insertAction(position++, base::make_unique_q<Ui::Menu::Action>(
			menu->menu(),
			menu->st().menu,
			text,
			std::move(callback),
			&st::menuIconCancel,
			&st::menuIconCancel));
	};
	insert(Tr("Cancel sending", "Отменить отправку"), [=] {
		Cancel(randomId);
	});
	if (count > 1) {
		insert(
			Tr("Cancel all sending (%1)", "Отменить все отправки (%1)")
				.arg(count),
			CancelAll);
	}
	if (position < int(menu->items().size())) {
		menu->insertAction(
			position,
			base::make_unique_q<Ui::Menu::Separator>(
				menu->menu(),
				menu->st().menu,
				menu->st().menu.separator));
	}
}

} // namespace Zengram
