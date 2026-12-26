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

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Zengram {

// Temporary join: Zengram leaves a group or a channel by itself at the
// chosen time, or at the next start if it was closed then. The time is kept
// only on this computer.
void StartTemporaryJoins(not_null<Main::Session*> session);

// "Join for a time" before joining, "Leave automatically" after that.
void AddTemporaryJoinAction(
	not_null<PeerData*> peer,
	not_null<Window::SessionController*> controller,
	const Ui::Menu::MenuCallback &addAction);

// Called right after joining by an invite link.
void LeaveInWeek(not_null<PeerData*> peer);

[[nodiscard]] rpl::producer<int> TemporaryJoinsCountValue(
	not_null<Main::Session*> session);
void ShowTemporaryJoinsBox(not_null<Window::SessionController*> controller);

} // namespace Zengram
