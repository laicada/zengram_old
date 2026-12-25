/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class PeerData;
class History;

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

// Chats hidden from the chat list, only on this computer. Nothing is
// deleted or archived. A private chat returns with any new message, groups
// and channels return with a mention, a reply or an own message.
[[nodiscard]] bool IsHiddenChat(not_null<const PeerData*> peer);

// Hidden chats that are already loaded and match all the search words.
[[nodiscard]] std::vector<not_null<History*>> FindHiddenChats(
	not_null<Main::Session*> session,
	const QStringList &words);

// Returns the chats which got new messages.
void StartHiddenChats(not_null<Main::Session*> session);

// Called with fresh data of the chat from the server: something could have
// arrived while Zengram was closed.
void CheckHiddenChat(not_null<History*> history);

// "Hide from the list" or "Return to the list".
void AddHideChatAction(
	not_null<History*> history,
	not_null<Window::SessionController*> controller,
	const Ui::Menu::MenuCallback &addAction);

[[nodiscard]] rpl::producer<int> HiddenChatsCountValue(
	not_null<Main::Session*> session);
void ShowHiddenChatsBox(not_null<Window::SessionController*> controller);

} // namespace Zengram
