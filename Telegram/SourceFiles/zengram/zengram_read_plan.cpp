/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_read_plan.h"

#include <algorithm>
#include <cmath>

namespace Zengram {
namespace {

constexpr auto kMinute = 60;
constexpr auto kHour = 60 * kMinute;
constexpr auto kDayMinutes = 24 * 60;

// Nobody looks at the phone in the very minute the night ends.
constexpr auto kMorningFrom = 5 * kMinute;
constexpr auto kMorningSpread = 40 * kMinute;

[[nodiscard]] int MinuteOfDay(QTime time) {
	return time.hour() * 60 + time.minute();
}

} // namespace

QString ReadPaceKey(ReadPace pace) {
	switch (pace) {
	case ReadPace::Fast: return u"fast"_q;
	case ReadPace::Normal: return u"normal"_q;
	case ReadPace::Busy: return u"busy"_q;
	case ReadPace::AtOnce: return u"at_once"_q;
	case ReadPace::Never: return u"never"_q;
	}
	return QString();
}

std::optional<ReadPace> ReadPaceFromKey(const QString &key) {
	for (const auto pace : {
		ReadPace::Fast,
		ReadPace::Normal,
		ReadPace::Busy,
		ReadPace::AtOnce,
		ReadPace::Never,
	}) {
		if (ReadPaceKey(pace) == key) {
			return pace;
		}
	}
	return std::nullopt;
}

bool IsNight(QTime time, NightSpan night) {
	const auto now = MinuteOfDay(time);
	return (night.from <= night.till)
		? (now >= night.from && now < night.till)
		: (now >= night.from || now < night.till);
}

int ReadDelaySeconds(ReadPace pace, double random) {
	const auto between = [&](int from, int till) {
		// People answer sooner more often than later, so spread the
		// logarithm of the delay evenly, not the delay itself.
		const auto part = std::clamp(random, 0., 1.);
		return int(std::round(from * std::pow(double(till) / from, part)));
	};
	switch (pace) {
	case ReadPace::Fast: return between(kMinute, 10 * kMinute);
	case ReadPace::Normal: return between(10 * kMinute, 2 * kHour);
	case ReadPace::Busy: return between(3 * kHour, 8 * kHour);
	case ReadPace::AtOnce:
	case ReadPace::Never: break;
	}
	return 0;
}

QDateTime SkipNight(
		const QDateTime &when,
		NightSpan night,
		double random) {
	if (!IsNight(when.time(), night)) {
		return when;
	}
	auto morning = QDateTime(
		when.date(),
		QTime(night.till / 60, night.till % 60));
	if (morning <= when) {
		morning = QDateTime(when.date().addDays(1), morning.time());
	}
	// With a very long night the day may be shorter than the usual spread.
	const auto day = (night.from - night.till + kDayMinutes)
		% kDayMinutes
		* kMinute;
	const auto part = std::clamp(random, 0., 1.);
	const auto usual = kMorningFrom + part * kMorningSpread;
	return morning.addSecs(int(std::min(usual, part * (day - kMinute))));
}

} // namespace Zengram
