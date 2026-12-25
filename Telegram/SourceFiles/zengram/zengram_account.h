/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Zengram {

// Per-account local data, kept in tdata/zengram/<account>.json.
// Each named list is a set of peer ids.
[[nodiscard]] bool PeerInList(
	not_null<Main::Session*> session,
	const QString &list,
	PeerId peer);
[[nodiscard]] std::vector<PeerId> PeersInList(
	not_null<Main::Session*> session,
	const QString &list);
void SetPeerInList(
	not_null<Main::Session*> session,
	const QString &list,
	PeerId peer,
	bool in);
[[nodiscard]] rpl::producer<> ListChanges(
	not_null<Main::Session*> session,
	const QString &list);

// Per-account text values by key, for example notes.
[[nodiscard]] QString Text(
	not_null<Main::Session*> session,
	const QString &map,
	const QString &key);
void SetText(
	not_null<Main::Session*> session,
	const QString &map,
	const QString &key,
	const QString &value);

} // namespace Zengram
