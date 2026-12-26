/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_names.h"

#include "core/application.h"
#include "core/click_handler_types.h"
#include "data/data_changes.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "window/main_window.h"
#include "window/window_controller.h"
#include "zengram/zengram_settings.h"

#include <QtCore/QCryptographicHash>

namespace Zengram {
namespace {

constexpr auto kFirstRune = ushort(0x16A0);
constexpr auto kRunesCount = 75; // Letters only, without punctuation.
constexpr auto kMinWord = 4;
constexpr auto kWordSpread = 4;

struct Names {
	QString full;
	QString first;
};

// The salt is known only to this computer: without it anyone could find out
// whose runes they are by trying all the ids.
[[nodiscard]] QByteArray Digest(const QByteArray &seed, int index) {
	return QCryptographicHash::hash(
		NamesSalt() + seed + ':' + QByteArray::number(index),
		QCryptographicHash::Sha256);
}

[[nodiscard]] QString Runes(const QByteArray &seed, int length) {
	auto result = QString();
	result.reserve(length);
	for (auto index = 1; result.size() < length; ++index) {
		for (const auto byte : Digest(seed, index)) {
			if (result.size() == length) {
				break;
			}
			result.append(QChar(ushort(
				kFirstRune + (uchar(byte) % kRunesCount))));
		}
	}
	return result;
}

[[nodiscard]] Names MakeNames(const QByteArray &seed) {
	const auto lengths = Digest(seed, 0);
	const auto first = kMinWord + (uchar(lengths[0]) % kWordSpread);
	const auto second = kMinWord + (uchar(lengths[1]) % kWordSpread);
	const auto runes = Runes(seed, first + second);
	return {
		.full = runes.mid(0, first) + ' ' + runes.mid(first),
		.first = runes.mid(0, first),
	};
}

[[nodiscard]] QByteArray PeerSeed(PeerId id) {
	return "peer" + QByteArray::number(quint64(id.value));
}

[[nodiscard]] QByteArray TextSeed(const QString &text) {
	return "text" + text.trimmed().toLower().toUtf8();
}

[[nodiscard]] const Names &NamesOf(not_null<const PeerData*> peer) {
	// References to the values stay valid when the map grows.
	static auto cache = std::unordered_map<uint64, Names>();
	const auto key = uint64(peer->id.value);
	const auto i = cache.find(key);
	return (i != end(cache))
		? i->second
		: cache.emplace(key, MakeNames(PeerSeed(peer->id))).first->second;
}

// A person, no matter if the mode is on.
[[nodiscard]] bool IsPerson(not_null<const PeerData*> peer) {
	const auto user = peer->asUser();
	return user
		&& !user->isBot()
		&& !user->isServiceUser()
		&& !user->isNotificationsUser()
		&& !user->isRepliesChat()
		&& !user->isVerifyCodes()
		&& !user->isInaccessible();
}

void Replace(
		TextWithEntities &text,
		int offset,
		int length,
		const QString &with) {
	const auto delta = int(with.size()) - length;
	const auto till = offset + length;
	text.text.replace(offset, length, with);
	if (!delta) {
		return;
	}
	for (auto &entity : text.entities) {
		const auto from = entity.offset();
		const auto end = from + entity.length();
		if (from >= till) {
			entity.shiftRight(delta);
		} else if (from <= offset && end >= till) {
			entity.shrinkFromRight(-delta);
		}
	}
}

[[nodiscard]] PeerData *LinkPeer(
		not_null<Main::Session*> session,
		const EntityInText &entity,
		int linkIndex,
		const std::vector<ClickHandlerPtr> &links) {
	const auto prefix = u"internal:index"_q;
	const auto data = entity.data();
	if (entity.type() != EntityType::CustomUrl) {
		return nullptr;
	}
	const auto indexed = (data.size() == prefix.size() + 1)
		&& data.startsWith(prefix);
	if (!indexed && !data.isEmpty()) {
		return nullptr;
	}
	// Links without an index are numbered by the text parser in their order.
	const auto index = indexed
		? (int(data.back().unicode()) - 1)
		: linkIndex;
	if (index < 0 || index >= int(links.size()) || !links[index]) {
		return nullptr;
	}
	const auto id = links[index]->property(kPeerLinkPeerIdProperty);
	return id.isValid()
		? session->data().peerLoaded(PeerId(id.toULongLong()))
		: nullptr;
}

} // namespace

bool NameHidden(not_null<const PeerData*> peer) {
	return Streaming() && IsPerson(peer);
}

const QString &RuneName(not_null<const PeerData*> peer) {
	return NamesOf(peer).full;
}

const QString &RuneShortName(not_null<const PeerData*> peer) {
	return NamesOf(peer).first;
}

QString ShownUsername(not_null<const PeerData*> peer) {
	return ShownUsername(peer, peer->username());
}

QString ShownUsername(
		not_null<const PeerData*> peer,
		const QString &username) {
	return (username.isEmpty() || !NameHidden(peer))
		? username
		: RuneShortName(peer);
}

QString ShownMention(
		not_null<const PeerData*> peer,
		const QString &mention) {
	return mention.startsWith('@')
		? ('@' + ShownUsername(peer, mention.mid(1)))
		: mention;
}

QString ShownName(const QString &name) {
	return (Streaming() && !name.trimmed().isEmpty())
		? MakeNames(TextSeed(name)).full
		: name;
}

TextWithEntities WithShownMentions(
		not_null<Main::Session*> session,
		TextWithEntities text,
		bool post) {
	if (!Streaming()) {
		return text;
	}
	for (auto i = 0; i != int(text.entities.size());) {
		const auto entity = text.entities[i];
		const auto type = entity.type();
		const auto mention = (type == EntityType::Mention);
		if ((!mention && type != EntityType::MentionName)
			|| !entity.validForText(text.text.size())) {
			++i;
			continue;
		}
		const auto offset = entity.offset();
		const auto length = entity.length();
		const auto was = text.text.mid(offset, length);
		const auto username = mention ? was.mid(1) : QString();
		const auto mentionedId = mention
			? PeerId()
			: peerFromUser(UserId(TextUtilities::MentionNameDataToFields(
				entity.data()).userId));
		const auto peer = mention
			? session->data().peerByUsername(username)
			: session->data().peerLoaded(mentionedId);
		const auto hide = peer
			? NameHidden(peer)
			: mention
			? (!post && !username.endsWith(u"bot"_q, Qt::CaseInsensitive))
			: true;
		if (!hide) {
			++i;
			continue;
		}
		const auto skip = mention ? 1 : 0; // Keep the '@'.
		const auto seed = peer
			? PeerSeed(peer->id)
			: mentionedId
			? PeerSeed(mentionedId)
			: TextSeed(was);
		Replace(text, offset + skip, length - skip, Runes(seed, length - skip));
		if (!mention) {
			++i;
		} else if (const auto user = peer ? peer->asUser() : nullptr) {
			// An ordinary mention finds the person by its own text.
			text.entities[i] = EntityInText(
				EntityType::MentionName,
				offset,
				length,
				TextUtilities::MentionNameDataFromFields({
					.selfId = session->userId().bare,
					.userId = peerToUser(user->id).bare,
					.accessHash = user->accessHash(),
				}));
			++i;
		} else {
			text.entities.erase(text.entities.begin() + i);
		}
	}
	return text;
}

TextWithEntities WithShownNames(
		not_null<Main::Session*> session,
		TextWithEntities text,
		const std::vector<ClickHandlerPtr> &links) {
	auto linkIndex = 0;
	for (auto i = 0; i != int(text.entities.size()); ++i) {
		const auto entity = text.entities[i];
		const auto type = entity.type();
		const auto peer = LinkPeer(session, entity, linkIndex, links);
		if (type == EntityType::CustomUrl
			|| type == EntityType::Url
			|| type == EntityType::Mention
			|| type == EntityType::MentionName) {
			++linkIndex;
		}
		if (!peer
			|| !IsPerson(peer)
			|| peer->realName().isEmpty()
			|| !entity.validForText(text.text.size())) {
			continue;
		}
		const auto was = text.text.mid(entity.offset(), entity.length());
		const auto full = was.contains(RuneName(peer))
			|| was.contains(peer->realName());
		const auto runes = was.contains(RuneShortName(peer));
		if (!Streaming() && !runes) {
			continue; // Maybe an older name, it was right at that time.
		}
		const auto brief = !full
			&& (runes
				|| (!peer->realShortName().isEmpty()
					&& was.contains(peer->realShortName())));
		const auto &now = brief ? peer->shortName() : peer->name();
		if (was != now) {
			Replace(text, entity.offset(), entity.length(), now);
		}
	}
	return WithShownMentions(session, std::move(text), true);
}

void RefreshShownNames() {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		const auto session = account->maybeSession();
		if (!session) {
			continue;
		}
		auto &data = session->data();
		data.enumerateUsers([](not_null<UserData*> user) {
			if (IsPerson(user)) {
				user->shownNameChanged();
			}
		});
		data.refreshAllItemViews();
	}
	Core::App().enumerateWindows([](not_null<Window::Controller*> window) {
		window->widget()->updateTitle();
	});
}

} // namespace Zengram
