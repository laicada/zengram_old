/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class PeerData;
class UserData;

namespace Main {
class Session;
} // namespace Main

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Zengram {

// The time where a person lives, by the city set for them by hand.
// "14:32", empty if there is no city or the option is off.
[[nodiscard]] QString PeerTimeText(not_null<PeerData*> peer);

// Fires when any of the texts above could change.
[[nodiscard]] rpl::producer<> PeerTimeUpdates(
	not_null<Main::Session*> session);

// "Local time: 14:32, Berlin" for the profile, may be empty.
[[nodiscard]] rpl::producer<QString> PeerTimeValue(not_null<PeerData*> peer);

// "Set city" in the chat menu.
void AddPeerTimeAction(
	not_null<UserData*> user,
	not_null<Window::SessionController*> controller,
	const Ui::Menu::MenuCallback &addAction);

} // namespace Zengram
