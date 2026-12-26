/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QDateTime>

namespace Zengram {

// When a message that was read should be marked as read for others.
// Only the time math is here, without the rest of the app, to test it alone.

enum class ReadPace {
	Fast,   // 1 to 10 minutes.
	Normal, // 10 minutes to 2 hours.
	Busy,   // 3 to 8 hours.
	AtOnce, // For chosen people: like without ghost mode.
	Never,  // For chosen people: like ghost mode without the delay.
};

[[nodiscard]] QString ReadPaceKey(ReadPace pace);
[[nodiscard]] std::optional<ReadPace> ReadPaceFromKey(const QString &key);

// In minutes since midnight, the span may cross it. No night if equal.
struct NightSpan {
	int from = 0;
	int till = 0;
};

[[nodiscard]] bool IsNight(QTime time, NightSpan night);

// Here and below random is from 0 to 1.
[[nodiscard]] int ReadDelaySeconds(ReadPace pace, double random);

// The same time, or some time in the morning if it is at night.
[[nodiscard]] QDateTime SkipNight(
	const QDateTime &when,
	NightSpan night,
	double random);

} // namespace Zengram
