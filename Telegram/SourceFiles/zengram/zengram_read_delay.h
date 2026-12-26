/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "zengram/zengram_read_plan.h"

class History;
class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Zengram {

// "Human delay" of ghost mode: a chat that you read is marked as read for
// others too, but some time later, as if you were busy. Waiting chats are
// kept in the account file, so they survive a restart.

void StartReadDelay(not_null<Main::Session*> session);

// Goes offline first, if a delayed read has shown the account online.
// Application::quitPreventFinished is called after that.
[[nodiscard]] bool ReadDelayPreventsQuit();

// Ghost mode doesn't touch the chats of these people.
[[nodiscard]] bool ReadsAtOnce(not_null<History*> history);

// Ghost mode has read the chat only locally: tell the server later.
void DelayRead(not_null<History*> history, MsgId tillId);

// The chat was read on the server without us, up to this message.
void ReadWithoutDelay(not_null<History*> history, MsgId tillId);

// Whether my action in the chat should also mark it as read.
[[nodiscard]] bool ReadsOnAction(not_null<History*> history);

// "Typing..." in a chat that is not marked as read would give us away.
[[nodiscard]] bool HidesTyping(not_null<History*> history);

// How long to hold a message, so that the chat is marked as read a bit
// earlier. Zero if nothing waits in this chat or nobody would notice.
[[nodiscard]] crl::time HoldForRead(not_null<History*> history);

// Marks the chat as read right now, if it waits for that.
void ReadBeforeReply(not_null<History*> history);

// My message will be sent later: mark the chat as read before that.
void ReadBeforeScheduled(not_null<History*> history, TimeId date);

void DefaultPaceBox(not_null<Ui::GenericBox*> box);
[[nodiscard]] QString ReadPaceName(ReadPace pace);

void AddReadPaceAction(
	not_null<PeerData*> peer,
	not_null<Window::SessionController*> controller,
	const Ui::Menu::MenuCallback &addAction);

} // namespace Zengram
