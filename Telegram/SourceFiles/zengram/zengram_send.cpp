/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_send.h"

#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "main/main_session.h"
#include "ui/layers/show.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/menu/menu_action.h"
#include "ui/widgets/menu/menu_separator.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_controller.h"
#include "zengram/zengram_read_delay.h"
#include "zengram/zengram_settings.h"

#include "styles/style_menu_icons.h"

namespace Zengram {
namespace {

constexpr auto kUndoDelay = crl::time(5000);

// Messages scheduled further than that can be deleted without any hurry.
constexpr auto kHoldScheduledTill = TimeId(60);

struct Pending {
	uint64 id = 0;
	uint64 randomId = 0;
	base::weak_ptr<Main::Session> session;
	PeerId peerId = 0;
	std::vector<FullMsgId> items;
	HeldSend held;

	// Not zero when only the human delay of ghost mode holds the message.
	crl::time readHoldTill = 0;
};

struct State {
	std::vector<Pending> pending;
	base::flat_set<std::pair<uint64, FullMsgId>> delayed;
	base::weak_ptr<Ui::Toast::Instance> toast;
	uint64 autoincrement = 0;
	int unanswered = 0;
	bool quitting = false;
};

[[nodiscard]] State &Instance() {
	static auto result = State();
	return result;
}

[[nodiscard]] std::vector<not_null<HistoryItem*>> LookupItems(
		const Pending &pending) {
	auto result = std::vector<not_null<HistoryItem*>>();
	if (const auto session = pending.session.get()) {
		for (const auto &id : pending.items) {
			if (const auto item = session->data().message(id)) {
				result.push_back(item);
			}
		}
	}
	return result;
}

void HideToastIfDone() {
	auto &state = Instance();
	if (!state.pending.empty()) {
		return;
	} else if (const auto toast = state.toast.get()) {
		toast->hideAnimated();
	}
}

void CancelTaken(const Pending &pending) {
	const auto session = pending.session.get();
	if (!session) {
		return;
	}
	const auto items = LookupItems(pending);
	if (!items.empty()) {
		session->data().destroyMessagesWithCacheCleanup(items);
	}
	if (pending.randomId) {
		session->data().unregisterMessageRandomId(pending.randomId);
	}
	pending.held.cancelled();
	session->data().sendHistoryChangeNotifications();
}

void SendTaken(Pending &&pending) {
	const auto session = pending.session.get();
	if (!session) {
		return;
	} else if (!pending.items.empty() && LookupItems(pending).empty()) {
		// The user has deleted the message while it was held.
		CancelTaken(pending);
		return;
	}
	auto replyTo = pending.held.replyTo;
	const auto target = replyTo.messageId;
	if (target.peer == pending.peerId && IsClientMsgId(target.msg)) {
		const auto item = session->data().message(target);
		if (!item || !item->isSending()) {
			// The replied message was cancelled or failed to send.
			replyTo = FullReplyTo{
				.messageId = (replyTo.topicRootId
					? FullMsgId(target.peer, replyTo.topicRootId)
					: FullMsgId()),
				.topicRootId = replyTo.topicRootId,
				.monoforumPeerId = replyTo.monoforumPeerId,
			};
		}
	}
	if (const auto history = session->data().historyLoaded(pending.peerId)) {
		ReadBeforeReply(history);
	}
	++Instance().unanswered;
	pending.held.send(replyTo);
}

[[nodiscard]] std::optional<Pending> Take(uint64 id) {
	auto &state = Instance();
	const auto i = ranges::find(state.pending, id, &Pending::id);
	if (i == end(state.pending)) {
		return std::nullopt;
	}
	auto result = std::move(*i);
	state.pending.erase(i);
	return result;
}

void Fire(uint64 id) {
	if (auto pending = Take(id)) {
		SendTaken(std::move(*pending));
		HideToastIfDone();
	}
}

void FireAll(not_null<History*> history) {
	auto ids = std::vector<uint64>();
	for (const auto &pending : Instance().pending) {
		if (pending.session.get() == &history->session()
			&& pending.peerId == history->peer->id) {
			ids.push_back(pending.id);
		}
	}
	for (const auto id : ids) {
		Fire(id);
	}
}

void Cancel(uint64 id) {
	if (const auto pending = Take(id)) {
		CancelTaken(*pending);
		HideToastIfDone();
	}
}

void CancelAll() {
	for (const auto &pending : base::take(Instance().pending)) {
		CancelTaken(pending);
	}
	HideToastIfDone();
}

[[nodiscard]] bool CanHold(
		not_null<History*> history,
		const SendItems &items) {
	if (Core::Quitting()) {
		return false;
	} else if (items.ids.empty()) {
		return items.withoutItems;
	}
	const auto item = history->owner().message(items.ids.front());
	return item
		&& !item->isBusinessShortcut()
		&& (!item->isScheduled()
			|| item->date() <= base::unixtime::now() + kHoldScheduledTill);
}

// Zero if the message is sent right away or is not known.
[[nodiscard]] TimeId ScheduledDate(
		not_null<History*> history,
		const SendItems &items) {
	const auto item = items.ids.empty()
		? nullptr
		: history->owner().message(items.ids.front());
	return item
		? (item->isScheduled() ? item->date() : 0)
		: items.scheduled;
}

// Sends all the messages of the chat in their order, if this one is not
// cancelled yet.
void FireWithOthers(uint64 id) {
	const auto &pending = Instance().pending;
	const auto i = ranges::find(pending, id, &Pending::id);
	const auto session = (i != end(pending)) ? i->session.get() : nullptr;
	const auto history = session
		? session->data().historyLoaded(i->peerId)
		: nullptr;
	if (history) {
		FireAll(history);
		HideToastIfDone();
	}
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

QString SendCancelledError() {
	return u"ZENGRAM_SEND_CANCELLED"_q;
}

bool IsSendCancelled(const QString &errorType) {
	return (errorType == u"CLIENT_"_q + SendCancelledError());
}

std::vector<int> ExistingItems(
		not_null<Main::Session*> session,
		const SendItems &items) {
	const auto all = ranges::views::ints(0, int(items.ids.size()));
	auto result = all | ranges::views::filter([&](int index) {
		return session->data().message(items.ids[index]) != nullptr;
	}) | ranges::to_vector;
	return result.empty() ? (all | ranges::to_vector) : result;
}

bool DelaySend(
		not_null<History*> history,
		uint64 randomId,
		SendItems items,
		HeldSend held) {
	auto &state = Instance();
	const auto session = &history->session();
	if (randomId && items.ids.empty()) {
		if (const auto id = history->owner().messageIdByRandomId(randomId)) {
			items.ids.push_back(id);
		}
	}
	const auto scheduled = ScheduledDate(history, items);
	const auto sentLater = scheduled
		&& (scheduled > base::unixtime::now() + kHoldScheduledTill);
	const auto hold = sentLater ? 0 : HoldForRead(history);
	if (sentLater) {
		ReadBeforeScheduled(history, scheduled);
	}
	const auto undo = Enabled(Option::UndoSend);
	const auto last = ranges::find_if(
		ranges::views::reverse(state.pending),
		[&](const Pending &pending) {
			return (pending.session.get() == session)
				&& (pending.peerId == history->peer->id)
				&& pending.readHoldTill;
		});
	const auto now = crl::now();

	// Later messages wait for those that are already held, and the server
	// itself holds the messages that are sent through the schedule.
	const auto readHoldTill = (undo || scheduled)
		? 0
		: (last != ranges::end(ranges::views::reverse(state.pending)))
		? std::max(last->readHoldTill, now + 1)
		: hold
		? (now + hold)
		: 0;

	// The same message may be sent again after a file reference refresh.
	if ((!undo && !readHoldTill)
		|| !CanHold(history, items)
		|| (!items.ids.empty()
			&& !state.delayed.emplace(
				session->uniqueId(),
				items.ids.front()).second)) {
		if (!sentLater) {
			ReadBeforeReply(history);
		}
		FireAll(history);
		return false;
	}
	state.pending.erase(
		ranges::remove_if(state.pending, [](const Pending &pending) {
			return !pending.session;
		}),
		end(state.pending));
	const auto id = ++state.autoincrement;
	state.pending.push_back({
		.id = id,
		.randomId = randomId,
		.session = base::make_weak(session),
		.peerId = history->peer->id,
		.items = std::move(items.ids),
		.held = std::move(held),
		.readHoldTill = readHoldTill,
	});
	if (readHoldTill) {
		ReadBeforeReply(history);
		base::call_delayed(readHoldTill - now, session, [=] {
			FireWithOthers(id);
		});
		return true;
	} else if (hold) {
		// Don't mark the chat as read while the message can be cancelled
		// for sure, but do that a bit before the message is sent.
		base::call_delayed(kUndoDelay - hold, session, [=] {
			if (ranges::contains(Instance().pending, id, &Pending::id)) {
				ReadBeforeReply(history);
			}
		});
	}
	base::call_delayed(kUndoDelay, session, [=] {
		Fire(id);
	});
	ShowUndoToast();
	return true;
}

void HeldSendFinished() {
	auto &state = Instance();
	if (state.unanswered > 0) {
		--state.unanswered;
	}
	if (state.quitting && !state.unanswered) {
		Core::App().quitPreventFinished();
	}
}

void HeldReplyTargetSent(
		not_null<Main::Session*> session,
		FullMsgId localId,
		MsgId realId) {
	if (!realId) {
		return;
	}
	for (auto &pending : Instance().pending) {
		if (pending.session.get() != session
			|| pending.held.replyTo.messageId != localId) {
			continue;
		}
		pending.held.replyTo.messageId.msg = realId;
		for (const auto &item : LookupItems(pending)) {
			const auto reply = item->Get<HistoryMessageReply>();
			item->setReplyFields(
				realId,
				item->topicRootId(),
				reply && reply->topicPost());
		}
	}
}

bool SendHeldBeforeQuit() {
	auto &state = Instance();
	state.quitting = true;
	for (auto &pending : base::take(state.pending)) {
		SendTaken(std::move(pending));
	}
	return state.unanswered > 0;
}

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
			&& ranges::contains(p.items, itemId);
	});
	if (i == end(state.pending)) {
		return;
	}
	const auto id = i->id;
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
		Cancel(id);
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
