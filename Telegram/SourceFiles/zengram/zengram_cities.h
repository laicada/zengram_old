/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>
#include <QtCore/QTimeZone>

#include <optional>
#include <vector>

// Cities to choose the time zone of a person by. This doesn't depend on
// the rest of the app.
namespace Zengram {

struct City {
	const char *english = nullptr;
	const char *russian = nullptr;
	const char *zone = nullptr;
};

[[nodiscard]] const std::vector<City> &Cities();
[[nodiscard]] QTimeZone CityZone(const City &city);

// By the start of any word of a name, in both languages.
[[nodiscard]] std::vector<const City*> FindCities(
	const QString &query,
	int limit);
[[nodiscard]] const City *CityByName(const QString &english);

// "UTC+3", "+5:30", in seconds.
[[nodiscard]] std::optional<int> ParseOffset(const QString &text);
[[nodiscard]] QString FormatOffset(int seconds);

} // namespace Zengram
