/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "data/data_msg_id.h"

class History;
class HistoryItem;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Zengram {

// The local messages of one send request. A request without them is not
// held, unless withoutItems says that nothing on the screen waits for it.
struct SendItems {
	std::vector<FullMsgId> ids;
	bool withoutItems = false;
	TimeId scheduled = 0; // When it is known only from the request.
};

struct HeldSend {
	FullReplyTo replyTo;
	Fn<void(FullReplyTo)> send;
	Fn<void()> cancelled; // Called after the local messages are destroyed.
};

// The error type that a send request gets when it is cancelled here.
[[nodiscard]] QString SendCancelledError();
[[nodiscard]] bool IsSendCancelled(const QString &errorType);

// The messages could be deleted while the request was held: returns the
// indices of those that still exist, or all of them if none does.
[[nodiscard]] std::vector<int> ExistingItems(
	not_null<Main::Session*> session,
	const SendItems &items);

// Undo send: when the option is on, holds a prepared message for a few
// seconds, with an "Undo" toast. Returns true when the message is held:
// send() is then called later, unless the user cancels it. The human delay
// of ghost mode holds a message too, for a shorter time. When it is not
// held, sends the held messages of this chat first, to keep the order.
[[nodiscard]] bool DelaySend(
	not_null<History*> history,
	uint64 randomId,
	SendItems items,
	HeldSend held);

// A request that was held is answered by the server.
void HeldSendFinished();

// A local message got its real id: held replies to it should use that one.
void HeldReplyTargetSent(
	not_null<Main::Session*> session,
	FullMsgId localId,
	MsgId realId);

// Sends everything that is held right now. Returns true while the server
// has not answered yet, Application::quitPreventFinished is called then.
[[nodiscard]] bool SendHeldBeforeQuit();

// Puts "Cancel sending" (and "Cancel all" when several messages are held)
// on top of the context menu of a message that undo send still holds.
void InsertUndoSendActions(
	not_null<Ui::PopupMenu*> menu,
	HistoryItem *item);

} // namespace Zengram
