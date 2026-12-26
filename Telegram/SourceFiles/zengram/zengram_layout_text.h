/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

#include <optional>
#include <utility>
#include <vector>

// Text typed in a wrong keyboard layout: "ghbdtn" instead of "привет".
// Only text processing is here, it doesn't depend on the rest of the app.
namespace Zengram::LayoutText {

enum class Layout {
	English,
	Russian,
	Ukrainian,
};

struct Run {
	int from = 0;
	int till = 0;
	bool latin = false; // Which letters it has now.
};
using Ranges = std::vector<std::pair<int, int>>; // From, till.

// The last words of the text that were typed in one alphabet. Links,
// mentions, commands and the "skip" ranges are never a part of it.
[[nodiscard]] std::optional<Run> FindRun(
	const QString &text,
	const Ranges &skip = {});

// The same for a text that was selected by hand: all of it.
[[nodiscard]] std::optional<Run> WholeRun(const QString &text);

// Always keeps the length of the text.
[[nodiscard]] QString Convert(
	const QString &text,
	Run run,
	Layout cyrillic,
	const Ranges &skip = {});

} // namespace Zengram::LayoutText
