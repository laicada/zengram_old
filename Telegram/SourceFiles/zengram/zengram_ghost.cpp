/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_ghost.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "data/data_channel.h"
#include "data/data_histories.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_read_delay.h"
#include "zengram/zengram_settings.h"

#include "styles/style_layers.h"

namespace Zengram {
namespace {

constexpr auto kScheduleDelay = TimeId(12);
constexpr auto kScheduleMediaDelay = TimeId(30);


// Undo send holds the request, the schedule should still be in future then.
constexpr auto kUndoSendDelay = TimeId(5);

auto StoriesAllowedOnce = false;

[[nodiscard]] TimeId ScheduleIn(TimeId delay) {
	return base::unixtime::now()
		+ delay
		+ (Enabled(Option::UndoSend) ? kUndoSendDelay : 0);
}

// Any of these actions may show us online, even without our own status.
void GoOffline(not_null<Main::Session*> session) {
	if (Enabled(Option::GhostAutoOffline) || HideOnline()) {
		session->api().request(MTPaccount_UpdateStatus(
			MTP_bool(true)
		)).send();
	}
}

// Reads the chat if it should be read, goes offline after that.
void ReadNowAndGoOffline(not_null<History*> history, bool scheduled = false) {
	const auto session = &history->session();
	const auto ghost = Enabled(Option::GhostRead) && !history->isForum();
	const auto last = (ghost && Enabled(Option::GhostReadOnAction))
		? history->lastServerMessage()
		: nullptr;

	// The human delay reads only what was seen here, not the whole chat.
	const auto tillId = last
		? last->id
		: (ghost && !scheduled && ReadsOnAction(history))
		? history->inboxReadTillId()
		: MsgId();
	if (!IsServerMsgId(tillId)) {
		if (!scheduled) {
			GoOffline(session);
		}
		return;
	}
	history->owner().histories().sendPendingReadInbox(history);
	ReadWithoutDelay(history, tillId);
	const auto api = &session->api();
	if (const auto channel = history->peer->asChannel()) {
		api->request(MTPchannels_ReadHistory(
			channel->inputChannel(),
			MTP_int(tillId)
		)).done([=] {
			GoOffline(session);
		}).fail([=] {
			GoOffline(session);
		}).send();
	} else {
		api->request(MTPmessages_ReadHistory(
			history->peer->input(),
			MTP_int(tillId)
		)).done([=](const MTPmessages_AffectedMessages &result) {
			session->api().applyAffectedMessages(history->peer, result);
			GoOffline(session);
		}).fail([=] {
			GoOffline(session);
		}).send();
	}
}

} // namespace

void ApplyGhostSchedule(
		Api::SendOptions &options,
		not_null<PeerData*> peer,
		bool withMedia) {
	if (!Enabled(Option::GhostSchedule)
		|| options.scheduled
		|| options.shortcutId
		|| options.price
		|| options.ttlSeconds
		|| options.suggest
		|| options.welcomeTemplate
		|| !options.stakeSeedHash.isEmpty()
		|| peer->isSelf()
		|| peer->isMonoforum()
		|| peer->starsPerMessageChecked()) {
		return;
	} else if (const auto user = peer->asUser(); user && user->isBot()) {
		return;
	}
	options.scheduled = ScheduleIn(withMedia
		? kScheduleMediaDelay
		: kScheduleDelay);
}

void RefreshGhostSchedule(Api::SendOptions &options) {
	if (Enabled(Option::GhostSchedule) && options.scheduled) {
		options.scheduled = std::max(
			options.scheduled,
			ScheduleIn(kScheduleDelay));
	}
}

bool HideOnline() {
	return Enabled(Option::GhostOnline) || Enabled(Option::GhostSchedule);
}

void AfterSent(not_null<History*> history, const MTPUpdates &result) {
	// A scheduled message doesn't show us online, and an extra status
	// request could refresh the "last seen" time.
	const auto scheduled = result.match([](const auto &data) {
		using Data = std::decay_t<decltype(data)>;
		if constexpr (MTPDupdates::Is<Data>()
			|| MTPDupdatesCombined::Is<Data>()) {
			return ranges::contains(
				data.vupdates().v,
				mtpc_updateNewScheduledMessage,
				&MTPUpdate::type);
		}
		return false;
	});
	ReadNowAndGoOffline(history, scheduled);
}

void AfterReaction(not_null<History*> history) {
	ReadNowAndGoOffline(history);
}

void AfterRead(not_null<Main::Session*> session) {
	if (HideOnline()) {
		GoOffline(session);
	}
}

bool AskGhostStories(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		Fn<void()> open) {
	if (base::take(StoriesAllowedOnce)
		|| !Enabled(Option::GhostStoriesAsk)
		|| Enabled(Option::GhostStories)
		|| peer->isSelf()) {
		return false;
	}
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(Tr("Ghost mode", "Режим призрака")));
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			Tr(
				"The author will see your view. View stories anonymously?",
				"Автор увидит ваш просмотр. Смотреть истории незаметно?"),
			st::boxLabel));
		const auto go = [=](bool ghost) {
			if (ghost) {
				SetEnabled(Option::GhostStories, true);
			}
			box->closeBox();
			StoriesAllowedOnce = true;
			open();
			StoriesAllowedOnce = false;
		};
		box->addButton(
			rpl::single(Tr("Turn on", "Включить")),
			[=] { go(true); });
		box->addButton(
			rpl::single(Tr("Not now", "Не сейчас")),
			[=] { go(false); });
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
	}));
	return true;
}

} // namespace Zengram
