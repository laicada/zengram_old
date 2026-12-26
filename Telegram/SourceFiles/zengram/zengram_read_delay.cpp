/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_read_delay.h"

#include "api/api_updates.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/random.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_histories.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_account.h"
#include "zengram/zengram_ghost.h"
#include "zengram/zengram_settings.h"

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Zengram {
namespace {

const auto kDelayedReads = u"delayed_reads"_q;
const auto kReadPaces = u"read_paces"_q;

// The clock may jump and the computer may sleep, so don't trust one long
// timer.
constexpr auto kMaxWait = crl::time(60 * 1000);

// Only groups up to this size show who has read a message.
constexpr auto kReceiptsGroupLimit = 100;

struct DelayedRead {
	MsgId tillId = 0;
	TimeId due = 0;
	uint64 accessHash = 0; // The chat may be not loaded after a restart.
	bool beforeSend = false; // My scheduled message goes right after it.
	bool started = false; // Going online for it, or already requested.
	MsgId requestedTill = 0;
};

[[nodiscard]] double RandomPart() {
	return base::RandomValue<uint32>()
		/ double(std::numeric_limits<uint32>::max());
}

[[nodiscard]] int RandomBetween(int from, int till) {
	return from + base::RandomIndex(till - from + 1);
}

[[nodiscard]] bool Active() {
	return Enabled(Option::HumanRead) && Enabled(Option::GhostRead);
}

[[nodiscard]] QString PeerKey(PeerId peer) {
	return QString::number(peer.value);
}

[[nodiscard]] std::optional<ReadPace> OwnPace(
		not_null<Main::Session*> session,
		PeerId peer) {
	return ReadPaceFromKey(Text(session, kReadPaces, PeerKey(peer)));
}

[[nodiscard]] ReadPace PaceFor(
		not_null<Main::Session*> session,
		PeerId peer) {
	return OwnPace(session, peer).value_or(HumanReadPace());
}

[[nodiscard]] TimeId MoveFromNight(TimeId when) {
	return base::unixtime::serialize(SkipNight(
		base::unixtime::parse(when),
		HumanReadNight(),
		RandomPart()));
}

[[nodiscard]] TimeId PlanDue(ReadPace pace) {
	return MoveFromNight(
		base::unixtime::now() + ReadDelaySeconds(pace, RandomPart()));
}

// What was read in the last seconds may be not reported to us yet.
void TakeRecentReads(not_null<History*> history) {
	if (Active()) {
		history->owner().histories().sendPendingReadInbox(history);
	}
}

class Reader final {
public:
	explicit Reader(not_null<Main::Session*> session);

	void add(not_null<History*> history, MsgId tillId);
	void drop(PeerId peer, MsgId tillId);
	void moveEarlier(PeerId peer, TimeId due);
	void readNow(PeerId peer);
	void paceChanged(PeerId peer);

	[[nodiscard]] bool waits(PeerId peer) const;
	[[nodiscard]] TimeId due(PeerId peer) const;
	[[nodiscard]] bool isQuitPrevent();

private:
	void load();
	void save(PeerId peer);
	void save(const std::vector<PeerId> &peers);
	void remove(PeerId peer);
	void clear();
	void replanDefault();
	void schedule();
	void check();
	void start(PeerId peer);
	void request(PeerId peer);
	void requested(PeerId peer, MsgId tillId, bool success);
	[[nodiscard]] bool showsOnlineFor(PeerId peer) const;
	[[nodiscard]] bool appearOnline();
	void disappear();

	const not_null<Main::Session*> _session;
	base::flat_map<PeerId, DelayedRead> _reads;
	base::Timer _timer;
	base::Timer _offlineTimer;
	mtpRequestId _quitRequestId = 0;
	crl::time _nextAllowed = 0;
	rpl::lifetime _lifetime;

};

base::flat_map<not_null<Main::Session*>, std::unique_ptr<Reader>> Readers;

[[nodiscard]] Reader *Lookup(not_null<Main::Session*> session) {
	const auto i = Readers.find(session);
	return (i != end(Readers)) ? i->second.get() : nullptr;
}

[[nodiscard]] Reader *Lookup(not_null<History*> history) {
	return Lookup(&history->session());
}

Reader::Reader(not_null<Main::Session*> session)
: _session(session)
, _timer([=] { check(); })
, _offlineTimer([=] { disappear(); }) {
	load();

	// What was due while Zengram was closed is not read at once.
	_nextAllowed = crl::now() + RandomBetween(15000, 60000);

	EnabledValue(
		Option::HumanRead
	) | rpl::on_next([=](bool enabled) {
		if (!enabled) {
			clear();
		}
	}, _lifetime);

	HumanReadPaceValue(
	) | rpl::skip(1) | rpl::on_next([=] {
		replanDefault();
	}, _lifetime);

	schedule();
}

void Reader::load() {
	for (const auto &text : Texts(_session, kDelayedReads)) {
		const auto peer = PeerId(PeerIdHelper{
			text.section(' ', 0, 0).toULongLong(),
		});
		const auto tillId = MsgId(text.section(' ', 1, 1).toLongLong());
		if (peer && IsServerMsgId(tillId)) {
			_reads.emplace(peer, DelayedRead{
				.tillId = tillId,
				.due = TimeId(text.section(' ', 2, 2).toLongLong()),
				.accessHash = text.section(' ', 3, 3).toULongLong(),
				.beforeSend = (text.section(' ', 4, 4) == u"1"_q),
			});
		}
	}
}

void Reader::save(PeerId peer) {
	save(std::vector<PeerId>{ peer });
}

void Reader::save(const std::vector<PeerId> &peers) {
	auto values = base::flat_map<QString, QString>();
	for (const auto &peer : peers) {
		const auto i = _reads.find(peer);
		values.emplace(PeerKey(peer), (i == end(_reads))
			? QString()
			: u"%1 %2 %3 %4 %5"_q
				.arg(peer.value)
				.arg(i->second.tillId.bare)
				.arg(i->second.due)
				.arg(i->second.accessHash)
				.arg(i->second.beforeSend ? 1 : 0));
	}
	SetTexts(_session, kDelayedReads, values);
}

void Reader::remove(PeerId peer) {
	if (_reads.remove(peer)) {
		save(peer);
	}
}

void Reader::clear() {
	auto changed = std::vector<PeerId>();
	for (const auto &[peer, read] : base::take(_reads)) {
		changed.push_back(peer);
	}
	save(changed);
	_timer.cancel();
}

void Reader::replanDefault() {
	auto changed = std::vector<PeerId>();
	for (auto &[peer, read] : _reads) {
		if (!read.started
			&& !read.beforeSend
			&& !OwnPace(_session, peer)) {
			read.due = PlanDue(HumanReadPace());
			changed.push_back(peer);
		}
	}
	save(changed);
	schedule();
}

void Reader::paceChanged(PeerId peer) {
	const auto i = _reads.find(peer);
	if (i == end(_reads)) {
		return;
	}
	const auto pace = PaceFor(_session, peer);
	if (pace == ReadPace::Never) {
		remove(peer);
	} else if (pace == ReadPace::AtOnce) {
		readNow(peer);
	} else if (!i->second.started && !i->second.beforeSend) {
		i->second.due = PlanDue(pace);
		save(peer);
		schedule();
	}
}

void Reader::add(not_null<History*> history, MsgId tillId) {
	const auto peer = history->peer;
	if (!IsServerMsgId(tillId)
		|| peer->isSelf()
		|| peer->isMonoforum()
		|| history->isForum()) {
		return;
	}
	const auto i = _reads.find(peer->id);
	if (i != end(_reads)) {
		// The time stays: both messages are noticed at once then.
		if (i->second.tillId < tillId) {
			i->second.tillId = tillId;
			save(peer->id);
		}
		return;
	}
	const auto pace = PaceFor(_session, peer->id);
	if (pace == ReadPace::Never) {
		return;
	}
	const auto user = peer->asUser();
	const auto channel = peer->asChannel();
	_reads.emplace(peer->id, DelayedRead{
		.tillId = tillId,
		.due = PlanDue(pace),
		.accessHash = (user
			? user->accessHash()
			: channel
			? channel->accessHash()
			: 0),
	});
	save(peer->id);
	schedule();
}

void Reader::drop(PeerId peer, MsgId tillId) {
	const auto i = _reads.find(peer);
	if (i != end(_reads) && i->second.tillId <= tillId) {
		remove(peer);
	}
}

void Reader::moveEarlier(PeerId peer, TimeId due) {
	const auto i = _reads.find(peer);
	if (i != end(_reads) && !i->second.started && i->second.due > due) {
		i->second.due = due;
		i->second.beforeSend = true;
		save(peer);
		schedule();
	}
}

bool Reader::waits(PeerId peer) const {
	const auto i = _reads.find(peer);
	return (i != end(_reads))
		&& (i->second.tillId > i->second.requestedTill);
}

TimeId Reader::due(PeerId peer) const {
	const auto i = _reads.find(peer);
	return (i != end(_reads) && !i->second.started) ? i->second.due : 0;
}

void Reader::schedule() {
	auto next = std::optional<TimeId>();
	for (const auto &[peer, read] : _reads) {
		if (!read.started && (!next || *next > read.due)) {
			next = read.due;
		}
	}
	if (!next) {
		_timer.cancel();
		return;
	}
	const auto wait = (*next - base::unixtime::now()) * crl::time(1000);
	_timer.callOnce(std::clamp(
		std::max(wait, _nextAllowed - crl::now()),
		crl::time(1000),
		kMaxWait));
}

void Reader::check() {
	const auto now = base::unixtime::now();
	const auto night = IsNight(
		base::unixtime::parse(now).time(),
		HumanReadNight());
	auto ready = PeerId();
	auto readyDue = TimeId();
	auto moved = std::vector<PeerId>();
	for (auto &[peer, read] : _reads) {
		if (read.started || read.due > now) {
			continue;
		} else if (night && !read.beforeSend) {
			// Zengram was closed or the night was changed after planning.
			read.due = MoveFromNight(now);
			moved.push_back(peer);
		} else if (!ready || readyDue > read.due) {
			ready = peer;
			readyDue = read.due;
		}
	}
	if (!moved.empty()) {
		save(moved);
	}
	if (ready && crl::now() >= _nextAllowed) {
		// One chat after another, like a person who goes through them.
		_nextAllowed = crl::now() + RandomBetween(4000, 20000);
		start(ready);
	}
	schedule();
}

void Reader::start(PeerId peer) {
	const auto i = _reads.find(peer);
	if (i == end(_reads)) {
		return;
	}
	i->second.started = true;
	if (!showsOnlineFor(peer) || !appearOnline()) {
		request(peer);
		return;
	}
	const auto wait = crl::time(RandomBetween(1000, 3000));
	base::call_delayed(wait, _session, [=] {
		if (waits(peer)) {
			request(peer);
		}
	});
}

void Reader::readNow(PeerId peer) {
	if (waits(peer)) {
		_reads.find(peer)->second.started = true;
		request(peer);
	}
}

void Reader::request(PeerId peer) {
	const auto i = _reads.find(peer);
	Assert(i != end(_reads));

	auto &read = i->second;
	const auto tillId = read.requestedTill = read.tillId;
	const auto loaded = _session->data().peerLoaded(peer);
	const auto api = &_session->api();
	const auto done = [=] {
		requested(peer, tillId, true);
	};
	const auto fail = [=] {
		requested(peer, tillId, false);
	};
	if (peerIsChannel(peer)) {
		const auto channel = loaded ? loaded->asChannel() : nullptr;
		api->request(MTPchannels_ReadHistory(
			(channel
				? channel->inputChannel()
				: MTP_inputChannel(
					MTP_long(peerToChannel(peer).bare),
					MTP_long(read.accessHash))),
			MTP_int(tillId)
		)).done(done).fail(fail).send();
	} else {
		api->request(MTPmessages_ReadHistory(
			(loaded
				? loaded->input()
				: peerIsUser(peer)
				? MTP_inputPeerUser(
					MTP_long(peerToUser(peer).bare),
					MTP_long(read.accessHash))
				: MTP_inputPeerChat(MTP_long(peerToChat(peer).bare))),
			MTP_int(tillId)
		)).done([=](const MTPmessages_AffectedMessages &result) {
			const auto &data = result.data();
			_session->updates().updateAndApply(
				data.vpts().v,
				data.vpts_count().v);
			done();
		}).fail(fail).send();
	}
}

void Reader::requested(PeerId peer, MsgId tillId, bool success) {
	const auto i = _reads.find(peer);
	if (i != end(_reads) && i->second.requestedTill == tillId) {
		const auto pace = PaceFor(_session, peer);
		if (i->second.tillId > tillId && pace != ReadPace::Never) {
			// Something else was read while the request was sent.
			i->second.started = false;
			i->second.requestedTill = 0;
			i->second.due = PlanDue(pace);
			i->second.beforeSend = false;
			save(peer);
			schedule();
		} else {
			remove(peer);
		}
	}
	// After a restart the chat is unread here until the server says else.
	const auto history = success
		? _session->data().historyLoaded(peer)
		: nullptr;
	if (history && history->inboxReadTillId() < tillId) {
		_session->data().histories().requestDialogEntry(history);
	}
	if (!_offlineTimer.isActive()) {
		AfterRead(_session);
	}
}

bool Reader::showsOnlineFor(PeerId peer) const {
	if (!Enabled(Option::HumanReadOnline)) {
		return false;
	}
	const auto loaded = _session->data().peerLoaded(peer);
	if (const auto user = loaded ? loaded->asUser() : nullptr) {
		return !user->isBot();
	} else if (const auto channel = loaded ? loaded->asChannel() : nullptr) {
		return channel->isMegagroup()
			&& (channel->membersCount() <= kReceiptsGroupLimit);
	}
	return !peerIsChannel(peer);
}

// False if there is nothing to wait for.
bool Reader::appearOnline() {
	if (_session->updates().lastWasOnline() || Core::Quitting()) {
		return false;
	}
	const auto already = _offlineTimer.isActive();
	_offlineTimer.callOnce(crl::time(RandomBetween(6000, 14000)));
	if (!already) {
		_session->api().request(MTPaccount_UpdateStatus(
			MTP_bool(false)
		)).send();
	}
	return true;
}

void Reader::disappear() {
	if (!_session->updates().lastWasOnline()) {
		_session->api().request(MTPaccount_UpdateStatus(
			MTP_bool(true)
		)).send();
	}
}

// Don't stay online after closing Zengram in the middle of a delayed read.
bool Reader::isQuitPrevent() {
	if (!_quitRequestId
		&& _offlineTimer.isActive()
		&& !_session->updates().lastWasOnline()) {
		_offlineTimer.cancel();
		const auto finish = [=] {
			_quitRequestId = 0;
			Core::App().quitPreventFinished();
		};
		_quitRequestId = _session->api().request(MTPaccount_UpdateStatus(
			MTP_bool(true)
		)).done(finish).fail(finish).send();
	}
	return (_quitRequestId != 0);
}

[[nodiscard]] QString PaceOptionText(ReadPace pace) {
	switch (pace) {
	case ReadPace::Fast: return Tr(
		"Fast: 1 to 10 minutes",
		"Быстро: от 1 до 10 минут");
	case ReadPace::Normal: return Tr(
		"Normal: 10 minutes to 2 hours",
		"Обычно: от 10 минут до 2 часов");
	case ReadPace::Busy: return Tr(
		"Busy all day: 3 to 8 hours",
		"Занят весь день: от 3 до 8 часов");
	case ReadPace::AtOnce: return Tr("At once", "Сразу");
	case ReadPace::Never: return Tr("Never", "Никогда");
	}
	Unexpected("Pace in PaceOptionText.");
}

constexpr auto kLikeOthers = -1;

void AddPaceOptions(
		not_null<Ui::GenericBox*> box,
		std::shared_ptr<Ui::RadiobuttonGroup> group,
		const std::vector<ReadPace> &paces) {
	for (const auto pace : paces) {
		box->addRow(
			object_ptr<Ui::Radiobutton>(
				box,
				group,
				int(pace),
				PaceOptionText(pace),
				st::settingsSendType),
			st::settingsSendTypePadding);
	}
}

void PeerPaceBox(not_null<Ui::GenericBox*> box, not_null<PeerData*> peer) {
	const auto session = &peer->session();
	const auto id = peer->id;
	const auto own = OwnPace(session, id);
	box->setTitle(rpl::single(Tr("Reading pace", "Темп прочтения")));
	const auto group = std::make_shared<Ui::RadiobuttonGroup>(
		own ? int(*own) : kLikeOthers);
	box->addRow(
		object_ptr<Ui::Radiobutton>(
			box,
			group,
			kLikeOthers,
			Tr("Like everyone (%1)", "Как у всех (%1)").arg(
				ReadPaceName(HumanReadPace()).toLower()),
			st::settingsSendType),
		st::settingsSendTypePadding);
	AddPaceOptions(box, group, {
		ReadPace::Fast,
		ReadPace::Normal,
		ReadPace::Busy,
		ReadPace::AtOnce,
		ReadPace::Never,
	});
	const auto reader = Lookup(session);
	if (const auto due = reader ? reader->due(id) : 0) {
		Ui::AddSkip(box->verticalLayout());
		Ui::AddDividerText(box->verticalLayout(), rpl::single(Tr(
			"What you have read here will be marked as read %1.",
			"Прочитанное здесь отметится %1.").arg(
				langDateTime(base::unixtime::parse(due)))));
		box->addLeftButton(
			rpl::single(Tr("Mark now", "Отметить сейчас")),
			crl::guard(session, [=] {
				if (const auto reader = Lookup(session)) {
					reader->readNow(id);
				}
				box->closeBox();
			}));
	}
	box->addButton(tr::lng_settings_save(), crl::guard(session, [=] {
		const auto value = group->current();
		const auto now = (value == kLikeOthers)
			? std::optional<ReadPace>()
			: ReadPace(value);
		if (now != own) {
			SetText(
				session,
				kReadPaces,
				PeerKey(id),
				now ? ReadPaceKey(*now) : QString());
			if (const auto reader = Lookup(session)) {
				reader->paceChanged(id);
			}
		}
		box->closeBox();
	}));
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

} // namespace

void StartReadDelay(not_null<Main::Session*> session) {
	Readers.emplace(session, std::make_unique<Reader>(session));
	session->lifetime().add([=] {
		Readers.remove(session);
	});
}

bool ReadDelayPreventsQuit() {
	auto result = false;
	for (const auto &[session, reader] : Readers) {
		if (reader->isQuitPrevent()) {
			result = true;
		}
	}
	return result;
}

bool ReadsAtOnce(not_null<History*> history) {
	return Active()
		&& !history->isForum()
		&& (PaceFor(&history->session(), history->peer->id)
			== ReadPace::AtOnce);
}

void DelayRead(not_null<History*> history, MsgId tillId) {
	if (const auto reader = Active() ? Lookup(history) : nullptr) {
		reader->add(history, tillId);
	}
}

void ReadWithoutDelay(not_null<History*> history, MsgId tillId) {
	if (const auto reader = Lookup(history)) {
		reader->drop(history->peer->id, tillId);
	}
}

bool ReadsOnAction(not_null<History*> history) {
	return Active()
		&& !history->isForum()
		&& !history->peer->isMonoforum()
		&& !history->peer->isSelf()
		&& (PaceFor(&history->session(), history->peer->id)
			!= ReadPace::Never);
}

bool HidesTyping(not_null<History*> history) {
	const auto reader = Active() ? Lookup(history) : nullptr;
	return reader && reader->waits(history->peer->id);
}

crl::time HoldForRead(not_null<History*> history) {
	if (!Active()) {
		return 0;
	}
	TakeRecentReads(history);
	const auto reader = Lookup(history);
	const auto user = history->peer->asUser();
	return (reader
		&& reader->waits(history->peer->id)
		&& !history->peer->isBroadcast()
		&& !(user && user->isBot()))
		? crl::time(RandomBetween(2000, 4000))
		: 0;
}

void ReadBeforeReply(not_null<History*> history) {
	TakeRecentReads(history);
	if (const auto reader = Lookup(history)) {
		reader->readNow(history->peer->id);
	}
}

void ReadBeforeScheduled(not_null<History*> history, TimeId date) {
	if (const auto reader = Lookup(history)) {
		reader->moveEarlier(
			history->peer->id,
			date - RandomBetween(20, 90));
	}
}

QString ReadPaceName(ReadPace pace) {
	switch (pace) {
	case ReadPace::Fast: return Tr("Fast", "Быстро");
	case ReadPace::Normal: return Tr("Normal", "Обычно");
	case ReadPace::Busy: return Tr("Busy all day", "Занят весь день");
	case ReadPace::AtOnce: return Tr("At once", "Сразу");
	case ReadPace::Never: return Tr("Never", "Никогда");
	}
	Unexpected("Pace in ReadPaceName.");
}

void DefaultPaceBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(rpl::single(Tr("Reading pace", "Темп прочтения")));
	const auto group = std::make_shared<Ui::RadiobuttonGroup>(
		int(HumanReadPace()));
	AddPaceOptions(box, group, {
		ReadPace::Fast,
		ReadPace::Normal,
		ReadPace::Busy,
	});
	box->addButton(tr::lng_settings_save(), [=] {
		SetHumanReadPace(ReadPace(group->current()));
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

void AddReadPaceAction(
		not_null<PeerData*> peer,
		not_null<Window::SessionController*> controller,
		const Ui::Menu::MenuCallback &addAction) {
	const auto user = peer->asUser();
	if (!Active()
		|| peer->isSelf()
		|| peer->isBroadcast()
		|| peer->isMonoforum()
		|| peer->isForum()
		|| (user && (user->isBot() || user->isInaccessible()))) {
		return;
	}
	addAction(
		Tr("Reading pace: %1", "Темп прочтения: %1").arg(
			ReadPaceName(PaceFor(&peer->session(), peer->id)).toLower()),
		[=] { controller->show(Box(PeerPaceBox, peer)); },
		&st::menuIconMarkRead);
}

} // namespace Zengram
