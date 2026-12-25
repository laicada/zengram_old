/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_crack.h"

#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/random.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "main/main_session.h"
#include "mtproto/dedicated_file_loader.h"
#include "settings.h"
#include "ui/abstract_button.h"
#include "ui/effects/animations.h"
#include "ui/layers/show.h"
#include "ui/painter.h"
#include "zengram/zengram_account.h"
#include "zengram/zengram_crack_shape.h"
#include "zengram/zengram_ghost.h"
#include "zengram/zengram_settings.h"

#include "styles/style_basic.h"

#include <QtCore/QDir>
#include <QtCore/QSaveFile>

#include <openssl/evp.h>

namespace Zengram {
namespace {

const auto kBotUsername = u"ZengramCrackBot"_q;
const auto kListChannel = u"zengram_crack"_q;
const auto kListHeader = "zengram-crack 1";
const auto kWishMap = u"crack"_q;

constexpr auto kFirstLoadDelay = crl::time(15 * 1000);
constexpr auto kLoadPeriod = crl::time(2 * 60 * 60 * 1000);
constexpr auto kLoadAfterChange = crl::time(3 * 60 * 1000);
constexpr auto kPublishTime = TimeId(2 * 60);
constexpr auto kRecentMessages = 5;

constexpr auto kAreaWidth = 14.;
constexpr auto kGrowDuration = crl::time(1400);

using Key = uint64;

struct ListData {
	base::flat_set<Key> list;
	base::flat_map<UserId, Key> keys;
	base::flat_set<UserId> computing;
	base::flat_set<uint64> sending;
	rpl::event_stream<> changes;

	std::unique_ptr<MTP::WeakInstance> mtp;
	std::unique_ptr<MTP::DedicatedLoader> loader;
	crl::time loadedAt = 0;
	TimeId loadedDate = 0;
	uint64 documentId = 0;
	bool started = false;
};

[[nodiscard]] ListData &Data() {
	// Never destroyed: the loader must not outlive the application.
	static const auto result = new ListData();
	return *result;
}

[[nodiscard]] QString CachePath() {
	return cWorkingDir() + u"tdata/zengram/crack.txt"_q;
}

[[nodiscard]] QString DownloadFolder() {
	return cWorkingDir() + u"tdata/zengram/crack"_q;
}

// Must match keyForUser() in server/crack.
[[nodiscard]] Key ComputeKey(UserId userId) {
	const auto password = QByteArray::number(qulonglong(userId.bare));
	const auto salt = QByteArray("zengram-crack-1");
	auto bytes = std::array<uchar, 8>();
	const auto success = EVP_PBE_scrypt(
		password.constData(),
		password.size(),
		reinterpret_cast<const uchar*>(salt.constData()),
		salt.size(),
		32768,
		8,
		1,
		64 * 1024 * 1024,
		bytes.data(),
		bytes.size());
	if (success != 1) {
		return 0;
	}
	auto result = Key(0);
	for (const auto byte : bytes) {
		result = (result << 8) | byte;
	}
	return result;
}

[[nodiscard]] std::optional<base::flat_set<Key>> ParseList(
		const QByteArray &bytes) {
	const auto lines = bytes.split('\n');
	if (lines.front().trimmed() != kListHeader) {
		return std::nullopt;
	}
	auto keys = std::vector<Key>();
	keys.reserve(lines.size());
	for (const auto &line : lines | ranges::views::drop(1)) {
		auto ok = false;
		const auto key = line.trimmed().toULongLong(&ok, 16);
		if (ok) {
			keys.push_back(key);
		}
	}
	return base::flat_set<Key>(keys.begin(), keys.end());
}

[[nodiscard]] QByteArray ReadFile(const QString &path) {
	auto file = QFile(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

[[nodiscard]] bool InList(UserId userId) {
	auto &data = Data();
	if (data.list.empty()) {
		return false;
	}
	const auto i = data.keys.find(userId);
	if (i != end(data.keys)) {
		return data.list.contains(i->second);
	} else if (data.computing.emplace(userId).second) {
		crl::async([=] {
			const auto key = ComputeKey(userId);
			crl::on_main([=] {
				auto &data = Data();
				data.computing.remove(userId);
				data.keys.emplace(userId, key);
				data.changes.fire({});
			});
		});
	}
	return false;
}

void FinishLoad(bool loaded) {
	auto &data = Data();
	data.loader = nullptr;
	data.mtp = nullptr;
	if (loaded) {
		data.loadedAt = crl::now();
		data.loadedDate = base::unixtime::now();
		data.changes.fire({});
	}
}

// Requests can't be destroyed from their own callbacks.
void FinishLoadLater(bool loaded) {
	crl::on_main([=] { FinishLoad(loaded); });
}

void ApplyFile(const QString &path, uint64 documentId) {
	auto &data = Data();
	const auto bytes = ReadFile(path);
	auto list = ParseList(bytes);
	if (!list) {
		FinishLoadLater(false);
		return;
	}
	data.list = std::move(*list);
	data.documentId = documentId;
	auto cache = QSaveFile(CachePath());
	if (cache.open(QIODevice::WriteOnly)) {
		cache.write(bytes);
		cache.commit();
	}
	FinishLoadLater(true);
}

struct Post {
	int32 messageId = 0;
	uint64 documentId = 0;
};

[[nodiscard]] std::optional<Post> FindPost(
		const MTPmessages_Messages &messages) {
	return messages.match([](const MTPDmessages_messagesNotModified &) {
		return std::optional<Post>();
	}, [](const auto &data) {
		for (const auto &message : data.vmessages().v) {
			if (message.type() != mtpc_message) {
				continue;
			}
			const auto &fields = message.c_message();
			const auto media = fields.vmedia();
			if (!media || media->type() != mtpc_messageMediaDocument) {
				continue;
			}
			const auto document = media->c_messageMediaDocument().vdocument();
			if (document && document->type() == mtpc_document) {
				return std::make_optional(Post{
					.messageId = fields.vid().v,
					.documentId = document->c_document().vid().v,
				});
			}
		}
		return std::optional<Post>();
	});
}

void LoadFile(const Post &post) {
	auto &data = Data();
	if (data.documentId == post.documentId) {
		FinishLoadLater(true);
		return;
	}
	const auto folder = DownloadFolder();
	QDir(folder).removeRecursively();
	QDir().mkpath(folder);
	MTP::StartDedicatedLoader(
		data.mtp.get(),
		{ .username = kListChannel, .postId = post.messageId },
		folder,
		[=](std::unique_ptr<MTP::DedicatedLoader> loader) {
			if (!loader) {
				FinishLoadLater(false);
				return;
			}
			auto &data = Data();
			data.loader = std::move(loader);
			data.loader->ready(
			) | rpl::on_next([=](const QString &path) {
				ApplyFile(path, post.documentId);
			}, data.loader->lifetime());
			data.loader->failed(
			) | rpl::on_next([=] {
				FinishLoadLater(false);
			}, data.loader->lifetime());
			data.loader->start();
		});
}

void Load(not_null<Main::Session*> session) {
	auto &data = Data();
	if (data.mtp) {
		return;
	}
	data.mtp = std::make_unique<MTP::WeakInstance>(
		base::make_weak(session));
	MTP::ResolveChannel(data.mtp.get(), kListChannel, [](
			const MTPInputChannel &channel) {
		const auto &fields = channel.c_inputChannel();
		Data().mtp->send(
			MTPmessages_GetHistory(
				MTP_inputPeerChannel(
					fields.vchannel_id(),
					fields.vaccess_hash()),
				MTP_int(0), // offset_id
				MTP_int(0), // offset_date
				MTP_int(0), // add_offset
				MTP_int(kRecentMessages),
				MTP_int(0), // max_id
				MTP_int(0), // min_id
				MTP_long(0)), // hash
			[](const MTPmessages_Messages &result) {
				if (const auto post = FindPost(result)) {
					LoadFile(*post);
				} else {
					FinishLoadLater(false);
				}
			},
			[](const MTP::Error &) { FinishLoadLater(false); });
	}, [] { FinishLoadLater(false); });
}

void LoadIfOld(not_null<Main::Session*> session) {
	const auto loadedAt = Data().loadedAt;
	if (!loadedAt || crl::now() - loadedAt >= kLoadPeriod / 2) {
		Load(session);
	}
}

// What was chosen in settings, until the bot got it and the list changed.
[[nodiscard]] std::optional<bool> Wish(not_null<Main::Session*> session) {
	const auto value = Text(session, kWishMap, u"shown"_q);
	const auto sent = Text(session, kWishMap, u"sent"_q).toInt();
	if (value.isEmpty()
		|| (sent && Data().loadedDate >= sent + kPublishTime)) {
		return std::nullopt;
	}
	return (value == u"1"_q);
}

[[nodiscard]] bool WishSent(not_null<Main::Session*> session) {
	return !Text(session, kWishMap, u"sent"_q).isEmpty();
}

void SetWishSent(not_null<Main::Session*> session, bool sent) {
	SetText(session, kWishMap, u"sent"_q, sent
		? QString::number(base::unixtime::now())
		: QString());
}

void SetWish(not_null<Main::Session*> session, std::optional<bool> shown) {
	SetText(session, kWishMap, u"shown"_q, !shown
		? QString()
		: *shown
		? u"1"_q
		: u"0"_q);
	SetWishSent(session, false);
	Data().changes.fire({});
}

void ResolveBot(
		not_null<Main::Session*> session,
		Fn<void(UserData*)> done) {
	if (const auto peer = session->data().peerByUsername(kBotUsername)) {
		done(peer->asUser());
		return;
	}
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(kBotUsername),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		const auto &data = result.data();
		session->data().processUsers(data.vusers());
		session->data().processChats(data.vchats());
		const auto peerId = peerFromMTP(data.vpeer());
		done(peerId ? session->data().peer(peerId)->asUser() : nullptr);
	}).fail([=] {
		done(nullptr);
	}).send();
}

void SendToBot(
		not_null<Main::Session*> session,
		not_null<UserData*> bot,
		bool shown,
		Fn<void(bool)> done) {
	const auto start = [=] {
		session->api().request(MTPmessages_StartBot(
			bot->inputUser(),
			MTP_inputPeerEmpty(),
			MTP_long(base::RandomValue<uint64>()),
			MTP_string(shown ? u"on"_q : u"off"_q)
		)).done([=](const MTPUpdates &result) {
			session->api().applyUpdates(result);
			AfterSent(session->data().history(bot), result);
			done(true);
		}).fail([=] {
			done(false);
		}).send();
	};
	if (!shown) {
		start();
		return;
	}
	// Someone who stopped the bot before could not start it again.
	session->api().request(MTPcontacts_Unblock(
		MTP_flags(0),
		bot->input()
	)).done([=] {
		bot->setIsBlocked(false);
		start();
	}).fail([=] {
		start();
	}).send();
}

void SendWish(
		not_null<Main::Session*> session,
		std::shared_ptr<Ui::Show> show) {
	const auto wish = Wish(session);
	if (!wish || !Data().sending.emplace(session->uniqueId()).second) {
		return;
	}
	const auto finish = [=](bool success) {
		Data().sending.remove(session->uniqueId());
		if (!success) {
			SetWish(session, std::nullopt);
			if (show) {
				show->showToast(Tr(
					"Could not reach the bot. Try again later.",
					"Не удалось связаться с ботом. Попробуйте позже."));
			}
		} else if (Wish(session).value_or(*wish) != *wish) {
			SendWish(session, show);
		} else {
			SetWishSent(session, true);
			base::call_delayed(kLoadAfterChange, session, [=] {
				Load(session);
			});
		}
	};
	ResolveBot(session, [=](UserData *bot) {
		if (bot && bot->isBot()) {
			SendToBot(session, bot, *wish, finish);
		} else {
			finish(false);
		}
	});
}

[[nodiscard]] bool HasCrack(not_null<UserData*> user) {
	return user->isSelf()
		? OwnCrack(&user->session())
		: InList(peerToUser(user->id));
}

} // namespace

void StartCrack(not_null<Main::Session*> session) {
	auto &data = Data();
	if (!data.started) {
		data.started = true;
		if (auto list = ParseList(ReadFile(CachePath()))) {
			data.list = std::move(*list);
		}
	}
	data.sending.remove(session->uniqueId());

	base::call_delayed(kFirstLoadDelay, session, [=] {
		LoadIfOld(session);
		if (!WishSent(session)) {
			SendWish(session, nullptr);
		}
	});
	data.changes.events() | rpl::filter([=] {
		return WishSent(session) && !Wish(session);
	}) | rpl::on_next([=] {
		SetText(session, kWishMap, u"shown"_q, QString());
		SetWishSent(session, false);
	}, session->lifetime());
	const auto timer = session->lifetime().make_state<base::Timer>([=] {
		LoadIfOld(session);
	});
	timer->callEach(kLoadPeriod);
}

rpl::producer<bool> OwnCrackValue(not_null<Main::Session*> session) {
	return rpl::single(rpl::empty) | rpl::then(
		Data().changes.events()
	) | rpl::map([=] {
		return OwnCrack(session);
	}) | rpl::distinct_until_changed();
}

bool OwnCrack(not_null<Main::Session*> session) {
	const auto wish = Wish(session);
	return wish ? *wish : InList(session->userId());
}

void SetOwnCrack(
		not_null<Main::Session*> session,
		std::shared_ptr<Ui::Show> show,
		bool shown) {
	SetWish(session, shown);
	SendWish(session, std::move(show));
}

void SetupProfileCrack(
		not_null<Ui::RpWidget*> cover,
		not_null<PeerData*> peer,
		std::shared_ptr<Ui::Show> show,
		rpl::producer<std::optional<QColor>> background,
		rpl::producer<float64> opacity) {
	const auto user = peer->asUser();
	if (!user || user->isBot() || user->isServiceUser()) {
		return;
	}
	struct State {
		CrackShape shape;
		Ui::Animations::Simple growing;
		std::optional<QColor> background;
		float64 opacity = 1.;
		bool shown = false;
	};
	const auto scale = style::ConvertFloatScale(1.);
	const auto button = Ui::CreateChild<Ui::AbstractButton>(cover.get());
	const auto state = button->lifetime().make_state<State>();
	state->shape = GenerateCrack(peerToUser(user->id).bare, scale);
	button->setAccessibleName(Tr("Uses Zengram", "Пользуется Zengram"));
	button->resize(state->shape.size);
	button->move(0, 0);
	button->setMask(QRegion(CrackArea(
		state->shape,
		kAreaWidth * scale).toFillPolygon().toPolygon(), Qt::WindingFill));
	button->lower();
	button->hide();

	const auto refresh = [=] {
		button->setVisible(state->shown && state->opacity > 0.);
		button->update();
	};
	std::move(background) | rpl::on_next([=](std::optional<QColor> color) {
		state->background = color;
		button->update();
	}, button->lifetime());
	std::move(opacity) | rpl::on_next([=](float64 value) {
		state->opacity = value;
		refresh();
	}, button->lifetime());

	rpl::single(rpl::empty) | rpl::then(
		Data().changes.events()
	) | rpl::map([=] {
		return HasCrack(user);
	}) | rpl::distinct_until_changed(
	) | rpl::on_next([=](bool shown) {
		state->shown = shown;
		state->growing.stop();
		if (shown) {
			state->growing.start([=] {
				button->update();
			}, 0., 1., kGrowDuration, anim::easeOutCubic);
		}
		refresh();
	}, button->lifetime());

	button->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(button);
		p.setOpacity(state->opacity);
		PaintCrack(
			p,
			state->shape,
			CrackColorsOn(state->background.value_or(st::boxDividerBg->c)),
			scale,
			state->growing.value(1.));
	}, button->lifetime());

	button->setClickedCallback([=] {
		show->showToast(user->isSelf()
			? Tr(
				"Only Zengram users see this crack.",
				"Эту трещину видят только в Zengram.")
			: Tr("Uses Zengram", "Пользуется Zengram"));
	});
}

} // namespace Zengram
