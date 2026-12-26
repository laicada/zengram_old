/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "zengram/zengram_read_plan.h"

namespace Zengram {

// Local client options. They are kept in tdata/zengram.json, apart from
// the upstream settings, so that merging upstream stays simple.
enum class Option {
	GhostRead,    // Don't send read receipts.
	GhostOnline,  // Always appear offline.
	GhostTyping,  // Don't send "typing..." and other send actions.
	GhostStories, // Don't mark stories as viewed.
	KeepDeleted,  // Keep messages that others delete.
	KeepEdits,    // Remember previous versions of edited messages.
	HideAds,      // Don't request sponsored messages.
	WindowOnTop,  // Keep the main window above other windows.
	UndoSend,     // Hold sent messages for 5 seconds, with "Undo".
	QuietHours,   // Silence chosen chats at night (see QuietFrom/To).
	ForwardNoAuthor,  // Forward without sender names by default.
	CopyPlainText,    // Copy several messages without names and time.
	ShowIds,          // Show message and user ids.
	HideStoriesBar,   // Hide the stories bar above the chat list.
	HideCallButtons,  // Hide call buttons in chat and profile.
	LocalPins,        // Pin chats locally, beyond the server limit.
	SendUncompressed, // Send images as files by default.
	KeywordAlerts,    // Highlight keywords and notify even in muted chats.
	SearchFilters,    // Type, date and sender filters in global search.
	TranslateOwn,     // Translate own text in the message field.
	LocalTranscribe,  // On-device voice transcription without Premium.
	StreamerMode,     // Hide previews, notification text, phones and names.
	GhostAutoOffline, // Go offline right after sending something.
	GhostReadOnAction,  // Ghost read: still read a chat when acting in it.
	GhostSchedule,    // Send through the schedule, so as not to go online.
	GhostStoriesAsk,  // Offer ghost mode before opening stories.
	StripMetadata,    // Remove EXIF and other metadata from sent images.
	ConfirmCalls,     // Ask before a call.
	ConfirmStickers,  // Ask before sending a sticker.
	ConfirmVoice,     // Listen to a voice message before sending it.
	CleanLinks,       // Remove tracking parameters from links.
	ToBeginning,      // "To the beginning" in the chat menu.
	ShowSeconds,      // Seconds in the time of messages.
	ExactCounts,      // 12,483 instead of 12.4K.
	ClearFileNames,   // Chat and date in names of saved files.
	ShowRegistration, // Approximate registration date in profiles.
	Runes,            // A lock by the message field: send in runes.
	HumanRead,        // Ghost read: mark as read after a random time.
	HumanReadOnline,  // Appear online for a moment while doing that (on).
	VoiceParts,       // "Reply to a part" for voice messages.
	Experimental,     // Settings > Experimental is readable, not in runes.
	FixLayout,        // Shortcut for text typed in a wrong layout.
	CopyCode,         // "Copy code" button in notifications.
	HideServiceNoise, // Hide "joined", "left", "pinned" in groups.
	PeerTime,         // Local time of a person near the name.
	AutoUpdate,       // Check GitHub for new Zengram versions (on).
};

[[nodiscard]] bool Enabled(Option option);
void SetEnabled(Option option, bool enabled);
[[nodiscard]] rpl::producer<bool> EnabledValue(Option option);

// The quick ghost switch in the main menu. It is "on" while any of the
// five main ghost options (read, stories, online, typing, auto offline) is
// on. Turning it off remembers which ones were on, turning it on
// brings them back (all of them the first time).
// The whole ghost mode: active when all five options are on.
[[nodiscard]] bool GhostActive();
[[nodiscard]] rpl::producer<bool> GhostActiveValue();
void SetGhostActive(bool active);
[[nodiscard]] rpl::producer<int> GhostCountValue(); // How many of five.

// Random bytes of this computer, for the runes instead of names.
[[nodiscard]] const QByteArray &NamesSalt();

// Streamer mode: whether to hide something private right now.
[[nodiscard]] inline bool Streaming() {
	return Enabled(Option::StreamerMode);
}

// Zengram's own strings are not in the cloud language packs, so they are
// chosen here: Russian for a Russian interface, else English.
// Quiet hours, in minutes since midnight. The span may cross midnight.
[[nodiscard]] int QuietFrom();
[[nodiscard]] int QuietTo();
void SetQuietHours(int from, int to);
[[nodiscard]] rpl::producer<QString> QuietHoursLabel();
[[nodiscard]] bool QuietNow();
[[nodiscard]] QString FormatMinutes(int minutes);
[[nodiscard]] std::optional<int> ParseMinutes(const QString &text);

// Human delay of ghost mode: the usual pace and the time of sleep.
[[nodiscard]] ReadPace HumanReadPace();
void SetHumanReadPace(ReadPace pace);
[[nodiscard]] rpl::producer<ReadPace> HumanReadPaceValue();
[[nodiscard]] NightSpan HumanReadNight();
void SetHumanReadNight(NightSpan night);
[[nodiscard]] rpl::producer<QString> HumanReadNightLabel();

// Two-letter code of the language own text was last translated to.
[[nodiscard]] QString TranslateTo();
void SetTranslateTo(const QString &code);

// Keywords: comma separated, matched case-insensitively.
[[nodiscard]] QString KeywordsText();
void SetKeywordsText(const QString &text);
[[nodiscard]] rpl::producer<QString> KeywordsValue();
struct KeywordMatch {
	int from = 0;
	int till = 0;
};
// Empty unless KeywordAlerts is on and the text has a keyword.
[[nodiscard]] std::optional<KeywordMatch> FindKeyword(const QString &text);

[[nodiscard]] QString Tr(const char *english, const char *russian);

// Starts app-wide helpers (usage counter, window on top). Safe to call more
// than once.
void StartApp();

// Seconds of active use today, updated every minute.
[[nodiscard]] rpl::producer<int> UsageTodayValue();
[[nodiscard]] QString FormatUsage(int seconds);

} // namespace Zengram
