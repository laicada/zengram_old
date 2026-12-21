/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class History;
class HistoryItem;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Zengram {

// Undo send: when the option is on, holds a prepared message for a few
// seconds, with an "Undo" toast. Returns true when the message is held:
// send() is then called later, unless the user cancels it.
[[nodiscard]] bool DelaySend(
	not_null<History*> history,
	uint64 randomId,
	Fn<void()> send);

// Puts "Cancel sending" (and "Cancel all" when several messages are held)
// on top of the context menu of a message that undo send still holds.
void InsertUndoSendActions(
	not_null<Ui::PopupMenu*> menu,
	HistoryItem *item);

} // namespace Zengram
