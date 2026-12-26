/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_peers.h"

#include "api/api_updates.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "tray.h"
#include "data/data_changes.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "lang/lang_keys.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "main/main_session.h"
#include "ui/layers/show.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "window/main_window.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_account.h"
#include "zengram/zengram_settings.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_row.h"
#include "data/notify/data_notify_settings.h"
#include "zengram/zengram_screenshot.h"
#include "zengram/zengram_details.h"
#include "zengram/zengram_hidden_chats.h"
#include "zengram/zengram_temporary_join.h"
#include "zengram/zengram_read_delay.h"
#include "zengram/zengram_peer_time.h"
#include "zengram/zengram_names.h"

#include <QtWidgets/QApplication>

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"

namespace Zengram {
namespace {

const auto kOnlineAlerts = u"online_alerts"_q;
const auto kHiddenSenders = u"hidden_senders"_q;
const auto kLocalPins = u"local_pins"_q;
const auto kSilentChats = u"silent_chats"_q;
const auto kMuteUntilReply = u"mute_until_reply"_q;
const auto kQuietChats = u"quiet_chats"_q;
const auto kNameHistory = u"name_history"_q;

[[nodiscard]] QString NameWithUsername(
		const QString &name,
		const QString &username) {
	return username.isEmpty() ? name : (name + u" (@"_q + username + ')');
}

void NameHistoryBox(not_null<Ui::GenericBox*> box, QString text) {
	box->setTitle(rpl::single(Tr("Name history", "История имён")));
	box->setWidth(st::boxWideWidth);
	const auto label = box->addRow(
		object_ptr<Ui::FlatLabel>(box, text, st::boxLabel));
	label->setSelectable(true);
	box->addButton(tr::lng_close(), [=] {
		box->closeBox();
	});
}

// Right after start many users arrive online at once: don't alert then.
constexpr auto kStartQuietPeriod = crl::time(15000);

void AlertOnline(not_null<UserData*> user) {
	const auto text = Tr("%1 is online", "%1 в сети").arg(user->name());
	if (!QApplication::activeWindow()) {
		// A toast inside of the window would not be noticed.
		Core::App().tray().showZengramMessage(text);
	}
	const auto window = Core::App().activePrimaryWindow();
	if (!window) {
		return;
	}
	window->uiShow()->showToast(text);
	QApplication::alert(window->widget());
}

// Rebuilds the views of a sender's messages in loaded groups.
void RefreshSender(not_null<Main::Session*> session, PeerId sender) {
	auto items = std::vector<not_null<HistoryItem*>>();
	const auto owner = &session->data();
	owner->enumerateGroups([&](not_null<PeerData*> peer) {
		const auto history = owner->historyLoaded(peer);
		if (!history) {
			return;
		}
		for (const auto &block : history->blocks) {
			for (const auto &view : block->messages) {
				const auto item = view->data();
				if (item->from()->id == sender) {
					items.push_back(item);
				}
			}
		}
	});
	for (const auto &item : items) {
		owner->requestItemViewRefresh(item);
	}
}

void SetSenderHidden(
		not_null<Main::Session*> session,
		PeerId sender,
		bool hidden) {
	SetPeerInList(session, kHiddenSenders, sender, hidden);
	RefreshSender(session, sender);
}

} // namespace

void RememberNameChange(
		not_null<PeerData*> peer,
		const QString &newName,
		const QString &newUsername) {
	const auto user = peer->asUser();
	if (!user
		|| user->isSelf()
		|| !user->isLoaded() // A short version without the username.
		|| peer->realName().isEmpty()) {
		return;
	}
	const auto was = NameWithUsername(
		peer->realName(),
		user->editableUsername());
	const auto now = NameWithUsername(newName, newUsername);
	if (was == now) {
		return;
	}
	const auto session = &peer->session();
	const auto key = QString::number(peer->id.value);
	const auto old = Text(session, kNameHistory, key);
	const auto line = QDate::currentDate().toString(u"dd.MM.yyyy"_q)
		+ u": "_q
		+ was
		+ QString::fromUtf8(" → ")
		+ now;
	SetText(
		session,
		kNameHistory,
		key,
		old.isEmpty() ? line : (old + '\n' + line));
}

bool IsQuietNow(not_null<PeerData*> peer) {
	return QuietNow() && PeerInList(&peer->session(), kQuietChats, peer->id);
}

bool IsSenderHidden(not_null<const HistoryItem*> item) {
	const auto peer = item->history()->peer;
	if (peer->isUser() || peer->isBroadcast() || item->out()) {
		return false;
	}
	return PeerInList(
		&item->history()->session(),
		kHiddenSenders,
		item->from()->id);
}

void AddHideSenderAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item) {
	const auto peer = item->history()->peer;
	const auto from = item->from();
	if (peer->isUser()
		|| peer->isBroadcast()
		|| item->out()
		|| from == peer
		|| !from->isUser()
		|| item->isService()) {
		return;
	}
	const auto session = &item->history()->session();
	const auto id = from->id;
	menu->addAction(
		Tr("Hide messages from %1", "Скрыть сообщения от %1").arg(
			from->shortName()),
		[=] { SetSenderHidden(session, id, true); },
		&st::menuIconBlock);
}

void RefreshLocalPins(not_null<Main::Session*> session);

void StartSession(not_null<Main::Session*> session) {
	StartApp();
	StartHiddenChats(session);
	StartTemporaryJoins(session);
	StartReadDelay(session);

	EnabledValue(
		Option::LocalPins
	) | rpl::skip(1) | rpl::on_next([=] {
		RefreshLocalPins(session);
	}, session->lifetime());

	// Go offline right now, not on the next status timer.
	rpl::merge(
		EnabledValue(Option::GhostOnline) | rpl::skip(1),
		EnabledValue(Option::GhostSchedule) | rpl::skip(1)
	) | rpl::on_next([=] {
		session->updates().updateOnline();
	}, session->lifetime());

	// "Mute until I reply": the first outgoing message unmutes the chat.
	session->data().newItemAdded(
	) | rpl::filter([=](not_null<HistoryItem*> item) {
		return item->out()
			&& !item->isService()
			&& !item->isScheduled()
			&& PeerInList(session, kMuteUntilReply, item->history()->peer->id);
	}) | rpl::on_next([=](not_null<HistoryItem*> item) {
		const auto peer = item->history()->peer;
		SetPeerInList(session, kMuteUntilReply, peer->id, false);
		session->data().notifySettings().update(peer, { .unmute = true });
	}, session->lifetime());

	struct State {
		base::flat_set<PeerId> online;
		crl::time started = 0;
	};
	const auto state = session->lifetime().make_state<State>();
	state->started = crl::now();

	session->changes().peerUpdates(
		Data::PeerUpdate::Flag::OnlineStatus
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		const auto user = update.peer->asUser();
		if (!user
			|| !PeerInList(session, kOnlineAlerts, user->id)) {
			return;
		}
		const auto now = base::unixtime::now();
		if (!user->lastseen().isOnline(now)) {
			state->online.remove(user->id);
		} else if (state->online.emplace(user->id).second
			&& (crl::now() - state->started >= kStartQuietPeriod)) {
			AlertOnline(user);
		}
	}, session->lifetime());
}

void FillPeerMenu(
		not_null<PeerData*> peer,
		not_null<Window::SessionController*> controller,
		const Ui::Menu::MenuCallback &addAction) {
	AddToBeginningAction(peer, controller, addAction);
	AddReadPaceAction(peer, controller, addAction);
	if (!peer->isSelf()) {
		const auto session = &peer->session();
		const auto id = peer->id;
		const auto silent = PeerInList(session, kSilentChats, id);
		addAction(
			(silent
				? Tr("Send with sound by default", "Отправлять со звуком")
				: Tr("Send silently by default", "Отправлять без звука по умолчанию")),
			[=] {
				SetPeerInList(session, kSilentChats, id, !silent);
				controller->showToast(silent
					? Tr("Messages will be sent with sound.", "Сообщения снова отправляются со звуком.")
					: Tr("Messages here will be sent without sound.", "Сообщения сюда будут отправляться без звука."));
			},
			&st::menuIconSilent);
		addAction(
			Tr("Screenshot of an area", "Скриншот области"),
			[=] { StartAreaScreenshot(controller, peer); },
			&st::menuIconPhoto);
		const auto waiting = PeerInList(session, kMuteUntilReply, id);
		addAction(
			(waiting
				? Tr("Cancel \"mute until I reply\"", "Отменить «без звука до ответа»")
				: Tr("Mute until I reply", "Без звука, пока я не отвечу")),
			[=] {
				SetPeerInList(session, kMuteUntilReply, id, !waiting);
				const auto settings = &session->data().notifySettings();
				if (waiting) {
					settings->update(peer, { .unmute = true });
				} else {
					settings->update(peer, { .forever = true });
					controller->showToast(Tr(
						"Muted until you send a message here.",
						"Чат без звука, пока вы не напишете в него."));
				}
			},
			&st::menuIconMute);
		const auto quiet = PeerInList(session, kQuietChats, id);
		addAction(
			(quiet
				? Tr("Remove from quiet hours", "Убрать из тихих часов")
				: Tr("Add to quiet hours", "Добавить в тихие часы")),
			[=] {
				SetPeerInList(session, kQuietChats, id, !quiet);
				controller->showToast(quiet
					? Tr("Removed from quiet hours.", "Чат убран из тихих часов.")
					: (Enabled(Option::QuietHours)
						? Tr(
							"Quiet hours: %1.",
							"Тихие часы: %1.")
						: Tr(
							"Added. Turn quiet hours on in Settings > Zengram (%1).",
							"Добавлено. Включите тихие часы в Настройки → Zengram (%1)."))
					.arg(FormatMinutes(QuietFrom())
						+ QString::fromUtf8("–")
						+ FormatMinutes(QuietTo())));
			},
			&st::menuIconMute);
	}
	const auto user = peer->asUser();
	if (!user
		|| user->isSelf()
		|| user->isBot()
		|| user->isInaccessible()) {
		return;
	}
	const auto session = &user->session();
	const auto id = user->id;
	if (PeerInList(session, kHiddenSenders, id)) {
		addAction(
			Tr("Show their messages in groups", "Показывать его сообщения в группах"),
			[=] { SetSenderHidden(session, id, false); },
			&st::menuIconShowAll);
	}
	AddPeerTimeAction(user, controller, addAction);
	const auto names = Text(session, kNameHistory, QString::number(id.value));
	if (!names.isEmpty() && !NameHidden(user)) {
		addAction(
			Tr("Name history", "История имён"),
			[=] { controller->show(Box(NameHistoryBox, names)); },
			&st::menuIconEdit);
	}
	const auto on = PeerInList(session, kOnlineAlerts, id);
	addAction(
		(on
			? Tr("Don't alert when online", "Не уведомлять о входе в сеть")
			: Tr("Alert when online", "Уведомить, когда в сети")),
		[=] {
			SetPeerInList(session, kOnlineAlerts, id, !on);
			controller->showToast(on
				? Tr("Alerts are off.", "Уведомления о входе в сеть выключены.")
				: Tr(
					"You'll see an alert when they come online.",
					"Zengram сообщит, когда человек появится в сети."));
		},
		&st::menuIconProfile);
}

} // namespace Zengram

namespace Zengram {

bool IsLocallyPinned(not_null<Main::Session*> session, PeerId peer) {
	return Enabled(Option::LocalPins)
		&& PeerInList(session, kLocalPins, peer);
}

void AddLocalPinAction(
		not_null<History*> history,
		const Ui::Menu::MenuCallback &addAction) {
	if (!Enabled(Option::LocalPins) || history->isPinnedDialog(0)) {
		return;
	}
	const auto session = &history->session();
	const auto id = history->peer->id;
	const auto pinned = PeerInList(session, kLocalPins, id);
	addAction(
		(pinned
			? Tr("Unpin locally", "Открепить (локально)")
			: Tr("Pin locally", "Закрепить локально")),
		[=] {
			SetPeerInList(session, kLocalPins, id, !pinned);
			if (const auto strong = session->data().historyLoaded(id)) {
				strong->updateChatListSortPosition();
			}
		},
		pinned ? &st::menuIconUnpin : &st::menuIconPin);
}

void RefreshLocalPins(not_null<Main::Session*> session) {
	auto list = std::vector<not_null<History*>>();
	for (const auto &row : *session->data().chatsList()->indexed()) {
		if (const auto history = row->history()) {
			if (PeerInList(session, kLocalPins, history->peer->id)) {
				list.push_back(history);
			}
		}
	}
	for (const auto &history : list) {
		history->updateChatListSortPosition();
	}
}

} // namespace Zengram

namespace Zengram {

bool IsSilentChat(not_null<PeerData*> peer) {
	return PeerInList(&peer->session(), kSilentChats, peer->id);
}

} // namespace Zengram
