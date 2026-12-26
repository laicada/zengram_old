/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/effects/animations.h"
#include "ui/text/text.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/tooltip.h"

class HistoryItem;
class PeerData;
struct HistoryMessageRunes;

namespace Api {
struct SendAction;
struct SendOptions;
} // namespace Api

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
class Show;
} // namespace Ui

namespace Zengram {

// Messages in runes. The server and other apps get only the runes, they
// are also what HistoryItem::originalText() returns, so that no request can
// send the readable text by mistake. HistoryItem::readableText() and
// translatedText() return the readable one.

// Whether the lock by the message field makes sense in this chat.
[[nodiscard]] bool RunesAvailable(not_null<PeerData*> peer);

// The lock is closed: everything written in this chat goes in runes.
[[nodiscard]] bool RunesOn(not_null<PeerData*> peer);
[[nodiscard]] rpl::producer<bool> RunesOnValue(not_null<PeerData*> peer);

[[nodiscard]] bool RunesForSending(
	not_null<PeerData*> peer,
	const Api::SendOptions &options);
// A message in runes stays in runes even when the lock is open.
[[nodiscard]] bool RunesForEditing(not_null<const HistoryItem*> item);

// Uses the secret word of the chat, if there is one. The result is empty if
// something went wrong, it is never the readable text. Formatting is dropped
// when it does not fit in the limit.
[[nodiscard]] TextWithEntities ToRunes(
	not_null<PeerData*> peer,
	const TextWithEntities &text,
	int limit = 0);

// How many characters to cut from the text so that they fit in the limit
// when written in runes.
[[nodiscard]] int RunesPartLimit(
	not_null<PeerData*> peer,
	const TextWithEntities &text,
	int limit);

// A caption that is too long in runes is taken out of the media message, the
// caller sends it as a separate one.
[[nodiscard]] TextWithTags TakeLongRunesCaption(
	not_null<PeerData*> peer,
	const Api::SendOptions &options,
	TextWithTags &caption);
void SendLongRunesCaptions(
	Api::SendAction action,
	std::vector<TextWithTags> captions);

// Two captions become one when a file is removed from an album.
[[nodiscard]] TextWithEntities JoinRunesCaptions(
	not_null<const HistoryItem*> first,
	not_null<const HistoryItem*> second);

// The edited text does not fit when written in runes.
[[nodiscard]] bool RunesEditTooLong(
	not_null<const HistoryItem*> item,
	const TextWithTags &text);
[[nodiscard]] bool RunesEditTooLong(
	not_null<const HistoryItem*> item,
	const TextWithEntities &text);
void ShowRunesTooLong();
void ShowRunesNoRich();

// Cheap: looks only at the beginning.
[[nodiscard]] bool RunesFound(const QString &text);

// Fills everything about the runes from the text of the message. Returns
// false if they are not ours.
[[nodiscard]] bool ReadRunes(
	not_null<HistoryItem*> item,
	const QString &text,
	HistoryMessageRunes &to);

// Runes turn into the text when the message is shown for the first time.
// Returns 1. when there is nothing to animate.
[[nodiscard]] float64 RunesRevealProgress(not_null<HistoryItem*> item);
[[nodiscard]] QRegion RunesRevealedRegion(
	const std::vector<Ui::Text::LineLayoutInfo> &lines,
	QPoint position,
	float64 progress);
void PaintRunesReveal(
	QPainter &p,
	const std::vector<Ui::Text::LineLayoutInfo> &lines,
	QPoint position,
	const QString &runes,
	float64 progress);

// Shown before the time of a message.
[[nodiscard]] QString RunesMark(not_null<const HistoryItem*> item);

void AddRunesActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item,
	std::shared_ptr<Ui::Show> show);

// The lock by the message field. Right click: the secret word.
class RunesLock final
	: public Ui::RippleButton
	, public Ui::AbstractTooltipShower {
public:
	RunesLock(
		QWidget *parent,
		std::shared_ptr<Ui::Show> show,
		not_null<PeerData*> peer);

	[[nodiscard]] not_null<PeerData*> peer() const {
		return _peer;
	}

	QString tooltipText() const override;
	QPoint tooltipPos() const override;
	bool tooltipWindowActive() const override;
	QAccessible::Role accessibilityRole() override;
	Ui::AccessibilityState accessibilityState() const override;

protected:
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;

	QImage prepareRippleMask() const override;
	QPoint prepareRippleStartPosition() const override;

private:
	void toggle();

	const std::shared_ptr<Ui::Show> _show;
	const not_null<PeerData*> _peer;
	base::unique_qptr<Ui::PopupMenu> _menu;
	Ui::Animations::Simple _closing;
	bool _on = false;
	bool _secret = false;

};

} // namespace Zengram
