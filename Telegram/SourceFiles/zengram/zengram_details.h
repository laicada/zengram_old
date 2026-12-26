/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class HistoryItem;
class PeerData;
class UserData;

namespace Api {
struct SendOptions;
} // namespace Api

namespace ChatHelpers {
struct FileChosen;
} // namespace ChatHelpers

namespace Ui {
class Show;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Zengram {

// Shows "Send this sticker?" and returns true if it should be confirmed:
// send() is called later then, only if the user agrees.
[[nodiscard]] bool ConfirmSticker(
	std::shared_ptr<Ui::Show> show,
	const ChatHelpers::FileChosen &chosen,
	Fn<void(ChatHelpers::FileChosen)> send);
[[nodiscard]] bool ConfirmSticker(
	std::shared_ptr<Ui::Show> show,
	not_null<DocumentData*> sticker,
	Fn<void()> send);

// Time under a message, with seconds when the option is on.
[[nodiscard]] QString FormatMessageTime(const QTime &time);

// "12.4K" or "12,483" when the option is on.
[[nodiscard]] QString FormatCount(int64 count);

// File names: "Chat_2026-12-24_15-30-10.jpg" instead of "photo_...".
// Without an item or the option these return the first argument.
[[nodiscard]] QString SavePrefix(
	const QString &prefix,
	const HistoryItem *item);
[[nodiscard]] TimeId SaveTime(TimeId time, const HistoryItem *item);
[[nodiscard]] QString SaveFileName(
	const QString &name,
	const HistoryItem *item);

// "To the beginning" in the chat menu.
void AddToBeginningAction(
	not_null<PeerData*> peer,
	not_null<Window::SessionController*> controller,
	const Ui::Menu::MenuCallback &addAction);

// "Joined", "left" and "pinned" in groups, except the ones about you.
[[nodiscard]] bool IsMembersChange(
	UserId self,
	PeerId from,
	const MTPMessageAction &action);
[[nodiscard]] bool IsServiceNoise(not_null<const HistoryItem*> item);

// The code for the "Copy code" button of a notification, empty if there is
// none or the option is off.
[[nodiscard]] QString NotificationCode(not_null<const HistoryItem*> item);
[[nodiscard]] QString CopyCodeActionId();
[[nodiscard]] QString CopyCodeText();

// Empty when the option is off.
[[nodiscard]] QString RegistrationText(not_null<UserData*> user);

} // namespace Zengram
