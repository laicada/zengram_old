/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class AudioMsgId;
class DocumentData;
class HistoryItem;

namespace Ui {
class PopupMenu;
class Show;
} // namespace Ui

namespace Zengram {

// Replying to a part of a voice message. The part is written in the text
// of the reply as "0:12 – 0:18": every Telegram app makes links of such
// times by itself, Zengram makes one link that also stops at the end.
// Times are in seconds.
struct VoicePart {
	TimeId from = 0;
	TimeId till = 0;
};

[[nodiscard]] QString VoicePartText(VoicePart part);

// Plays only this part and stops, without going to the next message.
void PlayVoicePart(
	not_null<DocumentData*> document,
	FullMsgId itemId,
	VoicePart part);
[[nodiscard]] bool VoicePartPlaying(const AudioMsgId &id);

// Turns two neighbour timestamp links with a dash between them into one.
[[nodiscard]] TextWithEntities JoinVoicePartLinks(
	TextWithEntities text,
	not_null<DocumentData*> document);

// "Reply to a part" for voice messages. The callback gets the text
// to insert in the field.
void AddVoicePartAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item,
	std::shared_ptr<Ui::Show> show,
	Fn<void(QString)> reply);

} // namespace Zengram
