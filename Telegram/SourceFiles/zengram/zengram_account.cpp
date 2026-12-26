/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_account.h"

#include "main/main_session.h"
#include "settings.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>

namespace Zengram {
namespace {

struct AccountData {
	QJsonObject object;
	base::flat_map<QString, base::flat_set<uint64>> lists;
	rpl::event_stream<QString> changes;
};

[[nodiscard]] QString FolderPath() {
	return cWorkingDir() + u"tdata/zengram/"_q;
}

[[nodiscard]] QString FilePath(uint64 account) {
	return FolderPath() + QString::number(account) + u".json"_q;
}

[[nodiscard]] AccountData &Data(not_null<Main::Session*> session) {
	static auto all = base::flat_map<uint64, std::unique_ptr<AccountData>>();
	const auto id = session->uniqueId();
	const auto i = all.find(id);
	if (i != end(all)) {
		return *i->second;
	}
	auto data = std::make_unique<AccountData>();
	auto file = QFile(FilePath(id));
	if (file.open(QIODevice::ReadOnly)) {
		data->object = QJsonDocument::fromJson(file.readAll()).object();
	}
	const auto lists = data->object.value(u"lists"_q).toObject();
	for (auto j = lists.begin(); j != lists.end(); ++j) {
		auto &set = data->lists[j.key()];
		for (const auto &value : j.value().toArray()) {
			set.emplace(value.toString().toULongLong());
		}
	}
	return *all.emplace(id, std::move(data)).first->second;
}

void Save(not_null<Main::Session*> session, AccountData &data) {
	auto lists = QJsonObject();
	for (const auto &[name, set] : data.lists) {
		auto array = QJsonArray();
		for (const auto value : set) {
			array.push_back(QString::number(value));
		}
		lists.insert(name, array);
	}
	data.object.insert(u"lists"_q, lists);

	QDir().mkpath(FolderPath());
	auto file = QSaveFile(FilePath(session->uniqueId()));
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(data.object).toJson(QJsonDocument::Indented));
		file.commit();
	}
}

} // namespace

bool PeerInList(
		not_null<Main::Session*> session,
		const QString &list,
		PeerId peer) {
	const auto &lists = Data(session).lists;
	const auto i = lists.find(list);
	return (i != end(lists)) && i->second.contains(peer.value);
}

std::vector<PeerId> PeersInList(
		not_null<Main::Session*> session,
		const QString &list) {
	const auto &lists = Data(session).lists;
	const auto i = lists.find(list);
	auto result = std::vector<PeerId>();
	if (i != end(lists)) {
		result.reserve(i->second.size());
		for (const auto value : i->second) {
			result.push_back(PeerId(PeerIdHelper{ value }));
		}
	}
	return result;
}

void SetPeerInList(
		not_null<Main::Session*> session,
		const QString &list,
		PeerId peer,
		bool in) {
	auto &data = Data(session);
	auto &set = data.lists[list];
	const auto changed = in
		? set.emplace(peer.value).second
		: set.remove(peer.value);
	if (changed) {
		Save(session, data);
		data.changes.fire_copy(list);
	}
}

rpl::producer<> ListChanges(
		not_null<Main::Session*> session,
		const QString &list) {
	return Data(session).changes.events(
	) | rpl::filter([=](const QString &name) {
		return (name == list);
	}) | rpl::to_empty;
}

QString Text(
		not_null<Main::Session*> session,
		const QString &map,
		const QString &key) {
	return Data(session).object.value(
		map
	).toObject().value(key).toString();
}

std::vector<QString> Texts(
		not_null<Main::Session*> session,
		const QString &map) {
	auto result = std::vector<QString>();
	const auto object = Data(session).object.value(map).toObject();
	for (const auto &value : object) {
		result.push_back(value.toString());
	}
	return result;
}

void SetText(
		not_null<Main::Session*> session,
		const QString &map,
		const QString &key,
		const QString &value) {
	SetTexts(session, map, { { key, value } });
}

void SetTexts(
		not_null<Main::Session*> session,
		const QString &map,
		const base::flat_map<QString, QString> &values) {
	auto &data = Data(session);
	auto object = data.object.value(map).toObject();
	auto changed = false;
	for (const auto &[key, value] : values) {
		if (object.value(key).toString() == value) {
			continue;
		}
		changed = true;
		if (value.isEmpty()) {
			object.remove(key);
		} else {
			object.insert(key, value);
		}
	}
	if (!changed) {
		return;
	}
	data.object.insert(map, object);
	Save(session, data);
	data.changes.fire_copy(map);
}

} // namespace Zengram
