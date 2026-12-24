/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_hidden_chats.h"

#include "boxes/peer_list_box.h"
#include "boxes/peer_list_controllers.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_unread_things.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/basic_click_handlers.h"
#include "ui/toast/toast.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_account.h"
#include "zengram/zengram_settings.h"

#include "styles/style_menu_icons.h"

namespace Zengram {
namespace {

const auto kHiddenChats = u"hidden_chats"_q;
const auto kHiddenChatsState = u"hidden_chats_state"_q;
constexpr auto kUndoDuration = crl::time(5000);

// What was in the chat when it was hidden.
struct HiddenState {
	MsgId lastId = 0;
	int mentions = 0;
	QString name; // To show in settings before the chat is loaded.
};

[[nodiscard]] QString StateKey(PeerId peer) {
	return QString::number(peer.value);
}

[[nodiscard]] HiddenState ReadState(
		not_null<Main::Session*> session,
		PeerId peer) {
	const auto text = Text(session, kHiddenChatsState, StateKey(peer));
	return {
		.lastId = MsgId(text.section(' ', 0, 0).toLongLong()),
		.mentions = text.section(' ', 1, 1).toInt(),
		.name = text.section(' ', 2),
	};
}

void WriteState(
		not_null<Main::Session*> session,
		PeerId peer,
		const HiddenState &state) {
	SetText(
		session,
		kHiddenChatsState,
		StateKey(peer),
		QString::number(state.lastId.bare)
			+ ' '
			+ QString::number(state.mentions)
			+ ' '
			+ state.name);
}

void Forget(not_null<Main::Session*> session, PeerId peer) {
	SetPeerInList(session, kHiddenChats, peer, false);
	SetText(session, kHiddenChatsState, StateKey(peer), QString());
}

void Return(not_null<Main::Session*> session, PeerId peer) {
	Forget(session, peer);
	if (const auto history = session->data().historyLoaded(peer)) {
		history->updateChatListSortPosition();
	}
}

void Hide(not_null<History*> history) {
	const auto session = &history->session();
	const auto last = history->lastServerMessage();
	WriteState(session, history->peer->id, {
		.lastId = last ? last->id : MsgId(),
		.mentions = history->unreadMentions().count(0),
		.name = history->peer->name(),
	});
	SetPeerInList(session, kHiddenChats, history->peer->id, true);
	history->updateChatListExistence();
}

// In groups and channels someone writes all the time.
[[nodiscard]] bool ReturnsWithAnyMessage(not_null<const PeerData*> peer) {
	return peer->isUser() || peer->isMonoforum();
}

[[nodiscard]] bool ReturnsWith(not_null<HistoryItem*> item) {
	return ReturnsWithAnyMessage(item->history()->peer)
		|| item->out()
		|| item->mentionsMe();
}

void ShowHiddenToast(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer) {
	const auto session = &peer->session();
	const auto id = peer->id;
	const auto about = ReturnsWithAnyMessage(peer)
		? Tr(
			"Chat hidden until a new message.",
			"Чат скрыт до нового сообщения.")
		: peer->isBroadcast()
		? Tr(
			"Channel hidden. Return it in Settings > Zengram.",
			"Канал скрыт. Вернуть: Настройки → Zengram.")
		: Tr(
			"Group hidden until a mention or a reply to you.",
			"Группа скрыта до упоминания или ответа вам.");
	const auto toast = std::make_shared<base::weak_ptr<Ui::Toast::Instance>>();
	const auto weak = base::make_weak(session);
	*toast = controller->showToast(Ui::Toast::Config{
		.text = tr::marked(about + u"   "_q).append(
			tr::link(tr::semibold(Tr("Undo", "Отменить")))),
		.filter = [=](const ClickHandlerPtr &, Qt::MouseButton button) {
			if (button == Qt::LeftButton) {
				if (const auto strong = weak.get()) {
					Return(strong, id);
				}
				if (const auto strong = toast->get()) {
					strong->hideAnimated();
				}
			}
			return false;
		},
		.duration = kUndoDuration,
	});
}

class HiddenRow final : public PeerListRowWithLink {
public:
	HiddenRow(not_null<PeerData*> peer, QString savedName)
	: PeerListRowWithLink(peer)
	, _savedName(std::move(savedName)) {
	}

	QString generateName() override {
		const auto name = PeerListRowWithLink::generateName();
		return name.isEmpty() ? _savedName : name;
	}

private:
	const QString _savedName;

};

class HiddenChatsController final : public PeerListController {
public:
	explicit HiddenChatsController(
		not_null<Window::SessionController*> window)
	: _window(window) {
	}

	Main::Session &session() const override {
		return _window->session();
	}

	void prepare() override {
		delegate()->peerListSetTitle(
			rpl::single(Tr("Hidden chats", "Скрытые чаты")));
		setDescriptionText(Tr(
			"No hidden chats. Right-click a chat to hide it.",
			"Скрытых чатов нет. Скрыть чат можно правой кнопкой."));
		ListChanges(
			&session(),
			kHiddenChats
		) | rpl::on_next([=] {
			refresh();
		}, lifetime());
		refresh();
	}

	void rowClicked(not_null<PeerListRow*> row) override {
		const auto peer = row->peer();
		if (!peer->isLoaded()) {
			_window->showToast(Tr(
				"This chat is not loaded yet. You can return it to the list.",
				"Чат ещё не загружен. Его можно вернуть в список."));
			return;
		}
		const auto window = _window;
		window->hideLayer();
		window->showPeerHistory(
			peer,
			Window::SectionShow::Way::ClearStack);
	}

	void rowRightActionClicked(not_null<PeerListRow*> row) override {
		Return(&session(), row->peer()->id);
	}

private:
	void refresh() {
		const auto list = PeersInList(&session(), kHiddenChats);
		for (auto i = delegate()->peerListFullRowsCount(); i != 0;) {
			const auto row = delegate()->peerListRowAt(--i);
			if (!ranges::contains(list, row->peer()->id)) {
				delegate()->peerListRemoveRow(row);
			}
		}
		for (const auto id : list) {
			if (delegate()->peerListFindRow(id.value)) {
				continue;
			}
			const auto peer = session().data().peer(id);
			auto row = std::make_unique<HiddenRow>(
				peer,
				ReadState(&session(), id).name);
			row->setActionLink(Tr("Return", "Вернуть"));
			row->setCustomStatus(ReturnsWithAnyMessage(peer)
				? Tr("until a new message", "до нового сообщения")
				: peer->isBroadcast()
				? Tr("until you return it", "пока не вернёте")
				: Tr(
					"until a mention or a reply",
					"до упоминания или ответа"));
			delegate()->peerListAppendRow(std::move(row));
		}
		delegate()->peerListRefreshRows();
	}

	const not_null<Window::SessionController*> _window;

};

} // namespace

bool IsHiddenChat(not_null<const PeerData*> peer) {
	return PeerInList(&peer->session(), kHiddenChats, peer->id);
}

std::vector<not_null<History*>> FindHiddenChats(
		not_null<Main::Session*> session,
		const QStringList &words) {
	auto result = std::vector<not_null<History*>>();
	for (const auto id : PeersInList(session, kHiddenChats)) {
		const auto history = session->data().historyLoaded(id);
		if (!history) {
			continue;
		}
		const auto &names = history->chatListNameWords();
		const auto matches = ranges::all_of(words, [&](const QString &word) {
			return ranges::any_of(names, [&](const QString &name) {
				return name.startsWith(word);
			});
		});
		if (matches) {
			result.push_back(history);
		}
	}
	return result;
}

void StartHiddenChats(not_null<Main::Session*> session) {
	session->data().newItemAdded(
	) | rpl::filter([=](not_null<HistoryItem*> item) {
		return IsHiddenChat(item->history()->peer) && ReturnsWith(item);
	}) | rpl::on_next([=](not_null<HistoryItem*> item) {
		Return(session, item->history()->peer->id);
	}, session->lifetime());

	// The chat was hidden while a message was still being sent: this
	// message is not a new one, though it gets its id only now.
	session->data().itemIdChanged(
	) | rpl::on_next([=](const Data::Session::IdChange &change) {
		const auto peer = change.newId.peer;
		if (!IsServerMsgId(change.newId.msg)
			|| !PeerInList(session, kHiddenChats, peer)) {
			return;
		}
		auto state = ReadState(session, peer);
		if (state.lastId < change.newId.msg) {
			state.lastId = change.newId.msg;
			WriteState(session, peer, state);
		}
	}, session->lifetime());

	// Old mentions were read: the next one should be noticed.
	session->changes().historyUpdates(
		Data::HistoryUpdate::Flag::UnreadMentions
	) | rpl::on_next([=](const Data::HistoryUpdate &update) {
		const auto history = update.history;
		if (!IsHiddenChat(history->peer)) {
			return;
		}
		auto state = ReadState(session, history->peer->id);
		const auto now = history->unreadMentions().count(0);
		if (now < state.mentions) {
			state.mentions = now;
			WriteState(session, history->peer->id, state);
		}
	}, session->lifetime());

	// After leaving and joining again the chat should be in the list.
	session->changes().peerUpdates(
		Data::PeerUpdate::Flag::ChannelAmIn
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		const auto channel = update.peer->asChannel();
		if (!channel || channel->amIn() || !IsHiddenChat(channel)) {
			return;
		}
		Forget(session, channel->id);
		const auto history = session->data().historyLoaded(channel);
		if (history
			&& history->folderKnown()
			&& history->isPinnedDialog(FilterId())) {
			session->data().setChatPinned(history, FilterId(), false);
		}
	}, session->lifetime());
}

void CheckHiddenChat(not_null<History*> history) {
	const auto peer = history->peer;
	if (!IsHiddenChat(peer)) {
		return;
	}
	const auto session = &history->session();
	auto state = ReadState(session, peer->id);
	const auto last = history->lastServerMessage();
	const auto mentions = history->unreadMentions().count(0);
	if ((last && last->id > state.lastId && ReturnsWith(last))
		|| (!peer->isUser() && mentions > state.mentions)) {
		Return(session, peer->id);
	} else if (mentions < state.mentions) {
		state.mentions = mentions;
		WriteState(session, peer->id, state);
	}
}

void AddHideChatAction(
		not_null<History*> history,
		not_null<Window::SessionController*> controller,
		const Ui::Menu::MenuCallback &addAction) {
	const auto peer = history->peer;
	const auto session = &history->session();
	if (IsHiddenChat(peer)) {
		addAction(
			Tr("Return to the list", "Вернуть в список"),
			[=] { Return(session, peer->id); },
			&st::menuIconShowInChat);
		return;
	}
	const auto channel = peer->asChannel();
	if (!history->inChatList()
		|| history->useTopPromotion()
		|| (channel && channel->isCommunity())) {
		return;
	}
	addAction(
		Tr("Hide from the list", "Скрыть из списка"),
		[=] {
			Hide(history);
			ShowHiddenToast(controller, peer);
		},
		&st::menuIconStealth);
}

rpl::producer<int> HiddenChatsCountValue(not_null<Main::Session*> session) {
	return rpl::single(rpl::empty) | rpl::then(
		ListChanges(session, kHiddenChats)
	) | rpl::map([=] {
		return int(PeersInList(session, kHiddenChats).size());
	});
}

void ShowHiddenChatsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box<PeerListBox>(
		std::make_unique<HiddenChatsController>(controller),
		[](not_null<PeerListBox*> box) {
			box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		}));
}

} // namespace Zengram
