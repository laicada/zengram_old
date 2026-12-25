/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class RpWidget;
class Show;
} // namespace Ui

namespace Zengram {

// "Uses Zengram": people who turned this on are in a list kept by a bot
// (see server/crack). The bot publishes the list in a channel as slow
// hashes of user ids, and every client downloads the whole list, so nobody
// learns whose profiles are being opened.
void StartCrack(not_null<Main::Session*> session);

[[nodiscard]] rpl::producer<bool> OwnCrackValue(
	not_null<Main::Session*> session);
[[nodiscard]] bool OwnCrack(not_null<Main::Session*> session);
void SetOwnCrack(
	not_null<Main::Session*> session,
	std::shared_ptr<Ui::Show> show,
	bool shown);

// Adds the crack to a profile cover, if this user is in the list.
void SetupProfileCrack(
	not_null<Ui::RpWidget*> cover,
	not_null<PeerData*> peer,
	std::shared_ptr<Ui::Show> show,
	rpl::producer<std::optional<QColor>> background,
	rpl::producer<float64> opacity);

} // namespace Zengram
