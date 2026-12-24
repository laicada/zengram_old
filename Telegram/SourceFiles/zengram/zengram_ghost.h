/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class History;
class PeerData;

namespace Api {
struct SendOptions;
} // namespace Api

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Zengram {

// Ghost mode helpers that act around sending.

// "Use the schedule": sends in a few seconds through the server schedule,
// so that sending does not show you online.
void ApplyGhostSchedule(
	Api::SendOptions &options,
	not_null<PeerData*> peer,
	bool withMedia);

// Uploading a file may take longer than the schedule delay: call it right
// before sending, so that the scheduled time is not in the past.
void RefreshGhostSchedule(Api::SendOptions &options);

// "Don't send online" or "use the schedule", which makes no sense if you
// are shown online while Zengram is just open.
[[nodiscard]] bool HideOnline();

// Called when a message or a reaction was sent: reads the chat ("read on
// actions") and goes offline again, if those options are on.
void AfterSent(not_null<History*> history, const MTPUpdates &result);
void AfterReaction(not_null<History*> history);

// Called when a chat was read on the server: goes offline again.
void AfterRead(not_null<Main::Session*> session);

// "Offer ghost mode for stories": asks before a story is opened. Returns
// true when a box was shown: open() is then called once the user chooses.
[[nodiscard]] bool AskGhostStories(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	Fn<void()> open);

} // namespace Zengram
