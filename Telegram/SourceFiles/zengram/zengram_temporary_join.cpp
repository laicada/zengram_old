/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_temporary_join.h"

#include "apiwrap.h"
#include "base/timer_rpl.h"
#include "base/unixtime.h"
#include "boxes/peer_list_box.h"
#include "boxes/peer_list_controllers.h"
#include "core/application.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "tray.h"
#include "ui/basic_click_handlers.h"
#include "ui/boxes/choose_date_time.h"
#include "ui/layers/generic_box.h"
#include "ui/toast/toast.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_account.h"
#include "zengram/zengram_settings.h"

#include <QtWidgets/QApplication>

#include "styles/style_menu_icons.h"

namespace Zengram {
namespace {

// Both the list of chats and the map with details for each of them.
const auto kTemporaryJoins = u"temporary_joins"_q;

constexpr auto kDay = TimeId(86400);
constexpr auto kWeek = 7 * kDay;
constexpr auto kMonth = 30 * kDay;

// One chat at a time, so that the toasts don't replace each other.
constexpr auto kCheckEach = crl::time(15000);
constexpr auto kRetryAfter = crl::time(5 * 60 * 1000);
constexpr auto kJoinTimeout = crl::time(5 * 60 * 1000);
constexpr auto kLeftToastDuration = crl::time(8000);

// The server may say that we joined a bit later than the time was set.
constexpr auto kJoinDateSlack = TimeId(60);

struct Term {
	TimeId till = 0;
	TimeId setAt = 0;
	uint64 accessHash = 0; // To find a channel that is not loaded yet.
	QString name; // To show in settings before the chat is loaded.
};

struct State {
	base::flat_map<PeerId, crl::time> nextTry;
};

[[nodiscard]] QString TermKey(PeerId peer) {
	return QString::number(peer.value);
}

[[nodiscard]] Term ReadTerm(not_null<Main::Session*> session, PeerId peer) {
	const auto text = Text(session, kTemporaryJoins, TermKey(peer));
	return {
		.till = TimeId(text.section(' ', 0, 0).toLongLong()),
		.setAt = TimeId(text.section(' ', 1, 1).toLongLong()),
		.accessHash = text.section(' ', 2, 2).toULongLong(),
		.name = text.section(' ', 3),
	};
}

void Forget(not_null<Main::Session*> session, PeerId peer) {
	SetPeerInList(session, kTemporaryJoins, peer, false);
	SetText(session, kTemporaryJoins, TermKey(peer), QString());
}

void SetTerm(not_null<PeerData*> peer, TimeId till) {
	const auto session = &peer->session();
	const auto channel = peer->asChannel();
	SetText(
		session,
		kTemporaryJoins,
		TermKey(peer->id),
		u"%1 %2 %3 "_q
			.arg(till)
			.arg(base::unixtime::now())
			.arg(channel ? channel->accessHash() : 0)
			+ peer->name());
	SetPeerInList(session, kTemporaryJoins, peer->id, true);
}

[[nodiscard]] bool AmIn(not_null<const PeerData*> peer) {
	const auto chat = peer->asChat();
	const auto channel = peer->asChannel();
	return chat ? chat->amIn() : (channel && channel->amIn());
}

// Leaving takes the rights away for good, so admins leave by themselves.
[[nodiscard]] bool AmAdmin(not_null<const PeerData*> peer) {
	const auto chat = peer->asChat();
	const auto channel = peer->asChannel();
	return chat
		? (chat->amCreator() || chat->hasAdminRights())
		: (channel && (channel->amCreator() || channel->hasAdminRights()));
}

[[nodiscard]] QString TillText(TimeId till) {
	return langDateTime(base::unixtime::parse(till));
}

void ShowSetToast(not_null<PeerData*> peer, TimeId till) {
	if (const auto window = Core::App().activePrimaryWindow()) {
		window->uiShow()->showToast((peer->isBroadcast()
			? Tr(
				"Zengram will leave this channel %1.",
				"Zengram выйдет из этого канала %1.")
			: Tr(
				"Zengram will leave this group %1.",
				"Zengram выйдет из этой группы %1.")).arg(TillText(till)));
	}
}

void SetWithToast(not_null<PeerData*> peer, TimeId till) {
	SetTerm(peer, till);
	ShowSetToast(peer, till);
}

// Joins first, if needed.
void Apply(not_null<PeerData*> peer, Fn<TimeId()> till) {
	if (AmIn(peer)) {
		SetWithToast(peer, till());
	} else if (const auto channel = peer->asChannel()) {
		// A group may ask to pass a check by its bot before joining, so
		// wait for the joining itself, not for the answer to the request.
		const auto session = &channel->session();
		const auto expires = crl::now() + kJoinTimeout;
		session->changes().peerUpdates(
			channel,
			Data::PeerUpdate::Flag::ChannelAmIn
		) | rpl::filter([=] {
			return channel->amIn();
		}) | rpl::take(1) | rpl::on_next([=] {
			if (crl::now() < expires) {
				SetWithToast(channel, till());
			}
		}, session->lifetime());
		session->api().joinChannel(channel);
	}
}

void Notify(not_null<PeerData*> peer, const QString &text, bool canReturn) {
	if (!QApplication::activeWindow()) {
		// A toast inside of the window would not be noticed.
		Core::App().tray().showZengramMessage(text);
	}
	// The account may be not the one shown now, so any window will do.
	const auto window = Core::App().activePrimaryWindow();
	if (!window) {
		return;
	}
	const auto show = window->uiShow();
	const auto channel = peer->asChannel();
	if (!canReturn || !channel || !channel->isPublic()) {
		show->showToast(text, kLeftToastDuration);
		return;
	}
	const auto toast = std::make_shared<base::weak_ptr<Ui::Toast::Instance>>();
	const auto weak = base::make_weak(&peer->session());
	*toast = show->showToast(Ui::Toast::Config{
		.text = tr::marked(text + u"   "_q).append(
			tr::link(tr::semibold(Tr("Return", "Вернуться")))),
		.filter = [=](const ClickHandlerPtr &, Qt::MouseButton button) {
			if (button == Qt::LeftButton) {
				if (const auto strong = weak.get()) {
					strong->api().joinChannel(channel);
				}
				if (const auto strong = toast->get()) {
					strong->hideAnimated();
				}
			}
			return false;
		},
		.duration = kLeftToastDuration,
	});
}

void NotifyLeft(not_null<PeerData*> peer) {
	Notify(
		peer,
		Tr(
			"Zengram left \"%1\": the time is up.",
			"Zengram вышел из «%1»: время истекло.").arg(peer->name()),
		true);
}

void Leave(not_null<PeerData*> peer) {
	const auto session = &peer->session();
	const auto id = peer->id;
	const auto done = [=] {
		Forget(session, id);
		NotifyLeft(peer);
	};
	const auto fail = [=](const MTP::Error &error) {
		// Everything else is tried again later.
		if (error.type() == u"USER_NOT_PARTICIPANT"_q
			|| error.type() == u"USER_CREATOR"_q) {
			Forget(session, id);
		}
	};
	if (const auto channel = peer->asChannel()) {
		session->api().leaveChannel(channel, [=] {
			session->data().deleteConversationLocally(channel);
			done();
		}, fail);
	} else if (const auto chat = peer->asChat()) {
		session->api().request(MTPmessages_DeleteChatUser(
			MTP_flags(0),
			chat->inputChat(),
			session->user()->inputUser()
		)).done([=](const MTPUpdates &result) {
			session->api().applyUpdates(result);
			done();
		}).fail(fail).send();
	}
}

// Whether there is nothing to leave anymore.
bool ForgetOrMove(not_null<PeerData*> peer) {
	const auto session = &peer->session();
	if (const auto migrated = peer->migrateTo()) {
		// The group became a supergroup. It may have its own term already.
		const auto till = ReadTerm(session, peer->id).till;
		Forget(session, peer->id);
		if (!PeerInList(session, kTemporaryJoins, migrated->id)) {
			SetTerm(migrated, till);
		}
		return true;
	} else if (!AmIn(peer)) {
		Forget(session, peer->id);
		return true;
	}
	return false;
}

// The chat has just been received from the server.
void LeaveIfStillDue(
		not_null<Main::Session*> session,
		PeerId id,
		TimeId joinedAt) {
	const auto term = ReadTerm(session, id);
	if (!PeerInList(session, kTemporaryJoins, id)
		|| term.till > base::unixtime::now()) {
		return;
	}
	const auto peer = session->data().peerLoaded(id);
	if (!peer) {
		Forget(session, id);
		return;
	}
	if (ForgetOrMove(peer)) {
		return;
	} else if (joinedAt > term.setAt + kJoinDateSlack) {
		// Left and joined again on another device: a new, usual join.
		Forget(session, id);
	} else if (AmAdmin(peer)) {
		Forget(session, id);
		Notify(
			peer,
			Tr(
				"The time in \"%1\" is up, but you are an admin there, so Zengram didn't leave.",
				"Время в «%1» истекло, но вы там админ, поэтому Zengram не вышел."
			).arg(peer->name()),
			false);
	} else {
		Leave(peer);
	}
}

[[nodiscard]] TimeId JoinedAt(
		not_null<Main::Session*> session,
		const MTPChatFull &full) {
	auto result = TimeId();
	full.match([&](const MTPDchatFull &data) {
		data.vparticipants().match([&](const MTPDchatParticipants &data) {
			for (const auto &participant : data.vparticipants().v) {
				participant.match([&](const MTPDchatParticipant &data) {
					if (UserId(data.vuser_id()) == session->userId()) {
						result = data.vdate().v;
					}
				}, [](const auto &) {
					// Admins don't leave by a term.
				});
			}
		}, [](const MTPDchatParticipantsForbidden &) {
		});
	}, [](const auto &) {
	});
	return result;
}

void RequestAndLeave(not_null<Main::Session*> session, PeerId id) {
	const auto fail = [=](const MTP::Error &error) {
		const auto &type = error.type();
		if (type == u"CHANNEL_INVALID"_q
			|| type == u"CHANNEL_PRIVATE"_q
			|| type == u"CHAT_ID_INVALID"_q) {
			Forget(session, id);
		}
	};
	if (peerIsChannel(id)) {
		const auto loaded = session->data().channelLoaded(peerToChannel(id));
		const auto hash = loaded
			? loaded->accessHash()
			: ReadTerm(session, id).accessHash;
		session->api().request(MTPchannels_GetChannels(
			MTP_vector<MTPInputChannel>(1, MTP_inputChannel(
				MTP_long(peerToChannel(id).bare),
				MTP_long(hash)))
		)).done([=](const MTPmessages_Chats &result) {
			result.match([&](const auto &data) {
				session->data().processChats(data.vchats());
			});
			const auto channel = session->data().channelLoaded(
				peerToChannel(id));
			LeaveIfStillDue(session, id, channel ? channel->date : 0);
		}).fail(fail).send();
	} else {
		session->api().request(MTPmessages_GetFullChat(
			MTP_long(peerToChat(id).bare)
		)).done([=](const MTPmessages_ChatFull &result) {
			const auto &data = result.data();
			session->data().processUsers(data.vusers());
			session->data().processChats(data.vchats());
			LeaveIfStillDue(
				session,
				id,
				JoinedAt(session, data.vfull_chat()));
		}).fail(fail).send();
	}
}

void CheckNext(not_null<Main::Session*> session, not_null<State*> state) {
	const auto now = base::unixtime::now();
	for (const auto id : PeersInList(session, kTemporaryJoins)) {
		// Not every way of leaving by hand is reported right away.
		const auto peer = session->data().peerLoaded(id);
		if (peer && ForgetOrMove(peer)) {
			continue;
		}
		if (ReadTerm(session, id).till > now) {
			continue;
		}
		auto &nextTry = state->nextTry[id];
		if (nextTry > crl::now()) {
			continue;
		}
		nextTry = crl::now() + kRetryAfter;
		RequestAndLeave(session, id);
		return;
	}
}

void ChooseTermBox(
		not_null<Ui::GenericBox*> box,
		not_null<PeerData*> peer,
		TimeId now) {
	const auto weak = base::make_weak(box);
	Ui::ChooseDateTimeBox(box, {
		.title = rpl::single(Tr("When to leave", "Когда выйти")),
		.submit = tr::lng_settings_save(),
		.done = [=](TimeId till) {
			Apply(peer, [=] { return till; });
			if (const auto strong = weak.get()) {
				strong->closeBox();
			}
		},
		.min = [] { return base::unixtime::now() + 60; },
		.time = now + kWeek,
	});
}

class TemporaryRow final : public PeerListRowWithLink {
public:
	TemporaryRow(not_null<PeerData*> peer, QString savedName)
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

class TemporaryJoinsController final : public PeerListController {
public:
	explicit TemporaryJoinsController(
		not_null<Window::SessionController*> window)
	: _window(window) {
	}

	Main::Session &session() const override {
		return _window->session();
	}

	void prepare() override {
		delegate()->peerListSetTitle(
			rpl::single(Tr("Temporary joins", "Временные вступления")));
		setDescriptionText(Tr(
			"Empty. The time is set in the menu of a group or a channel.",
			"Пусто. Срок ставится в меню группы или канала."));
		ListChanges(
			&session(),
			kTemporaryJoins
		) | rpl::on_next([=] {
			refresh();
		}, lifetime());
		refresh();
	}

	void rowClicked(not_null<PeerListRow*> row) override {
		const auto peer = row->peer();
		if (!peer->isLoaded()) {
			_window->showToast(Tr(
				"This chat is not loaded yet.",
				"Чат ещё не загружен."));
			return;
		}
		const auto window = _window;
		window->hideLayer();
		window->showPeerHistory(
			peer,
			Window::SectionShow::Way::ClearStack);
	}

	void rowRightActionClicked(not_null<PeerListRow*> row) override {
		Forget(&session(), row->peer()->id);
	}

private:
	void refresh() {
		const auto list = PeersInList(&session(), kTemporaryJoins);
		for (auto i = delegate()->peerListFullRowsCount(); i != 0;) {
			const auto row = delegate()->peerListRowAt(--i);
			if (!ranges::contains(list, row->peer()->id)) {
				delegate()->peerListRemoveRow(row);
			}
		}
		for (const auto id : list) {
			const auto term = ReadTerm(&session(), id);
			const auto status = Tr("leaves %1", "выход %1").arg(
				TillText(term.till));
			if (const auto row = delegate()->peerListFindRow(id.value)) {
				row->setCustomStatus(status);
				delegate()->peerListUpdateRow(row);
				continue;
			}
			auto row = std::make_unique<TemporaryRow>(
				session().data().peer(id),
				term.name);
			row->setActionLink(Tr("Stay", "Остаться"));
			row->setCustomStatus(status);
			delegate()->peerListAppendRow(std::move(row));
		}
		delegate()->peerListRefreshRows();
	}

	const not_null<Window::SessionController*> _window;

};

} // namespace

void StartTemporaryJoins(not_null<Main::Session*> session) {
	const auto state = session->lifetime().make_state<State>();

	base::timer_each(kCheckEach) | rpl::on_next([=] {
		CheckNext(session, state);
	}, session->lifetime());

	// After leaving by hand and joining again there is no term anymore.
	session->changes().peerUpdates(
		Data::PeerUpdate::Flag::ChannelAmIn
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		const auto channel = update.peer->asChannel();
		if (channel
			&& !channel->amIn()
			&& PeerInList(session, kTemporaryJoins, channel->id)) {
			Forget(session, channel->id);
		}
	}, session->lifetime());
}

void AddTemporaryJoinAction(
		not_null<PeerData*> peer,
		not_null<Window::SessionController*> controller,
		const Ui::Menu::MenuCallback &addAction) {
	const auto session = &peer->session();
	const auto id = peer->id;
	const auto channel = peer->asChannel();
	const auto in = AmIn(peer);
	if (AmAdmin(peer)
		|| (channel && (channel->isMonoforum() || channel->isCommunity()))
		|| (!in
			&& (!channel
				|| channel->isForbidden()
				|| channel->requestToJoin()))) {
		return;
	}
	const auto till = (in && PeerInList(session, kTemporaryJoins, id))
		? ReadTerm(session, id).till
		: TimeId();
	const auto fill = [=](not_null<Ui::PopupMenu*> menu) {
		const auto add = [&](
				const char *english,
				const char *russian,
				TimeId period) {
			menu->addAction(Tr(english, russian), [=] {
				Apply(peer, [=] { return base::unixtime::now() + period; });
			});
		};
		if (in) {
			add("In a day", "Через день", kDay);
			add("In 3 days", "Через 3 дня", 3 * kDay);
			add("In a week", "Через неделю", kWeek);
			add("In a month", "Через месяц", kMonth);
		} else {
			add("For a day", "На день", kDay);
			add("For 3 days", "На 3 дня", 3 * kDay);
			add("For a week", "На неделю", kWeek);
			add("For a month", "На месяц", kMonth);
		}
		menu->addAction(Tr("Choose the time...", "Выбрать время..."), [=] {
			controller->show(
				Box(ChooseTermBox, peer, base::unixtime::now()));
		});
		if (till) {
			menu->addSeparator();
			menu->addAction(Tr("Don't leave", "Не выходить"), [=] {
				Forget(session, id);
				controller->showToast(Tr(
					"Zengram won't leave by itself.",
					"Zengram больше не выйдет сам."));
			});
		}
	};
	addAction(Ui::Menu::MenuCallback::Args{
		.text = (till
			? Tr("Leaves %1", "Выход %1").arg(TillText(till))
			: in
			? Tr("Leave automatically", "Выйти автоматически")
			: Tr("Join for a time", "Вступить на время")),
		.handler = nullptr,
		.icon = &st::menuIconTimer,
		.fillSubmenu = fill,
	});
}

void LeaveInWeek(not_null<PeerData*> peer) {
	if (AmIn(peer)) {
		SetWithToast(peer, base::unixtime::now() + kWeek);
	}
}

rpl::producer<int> TemporaryJoinsCountValue(
		not_null<Main::Session*> session) {
	return rpl::single(rpl::empty) | rpl::then(
		ListChanges(session, kTemporaryJoins)
	) | rpl::map([=] {
		return int(PeersInList(session, kTemporaryJoins).size());
	});
}

void ShowTemporaryJoinsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box<PeerListBox>(
		std::make_unique<TemporaryJoinsController>(controller),
		[](not_null<PeerListBox*> box) {
			box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		}));
}

} // namespace Zengram
