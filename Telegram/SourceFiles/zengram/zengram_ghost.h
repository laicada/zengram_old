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

// Called when a message was sent: goes offline again ("auto offline")
// and reads the chat ("read on actions"), if those options are on.
void AfterSent(not_null<History*> history);

// Called when a reaction was sent: reads the chat for "read on actions".
void AfterReaction(not_null<History*> history);

// "Offer ghost mode for stories": asks before a story is opened. Returns
// true when a box was shown: open() is then called once the user chooses.
[[nodiscard]] bool AskGhostStories(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	Fn<void()> open);

} // namespace Zengram
