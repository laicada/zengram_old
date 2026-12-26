/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_layout_text.h"

#include <QtCore/QRegularExpression>

#include <algorithm>

namespace Zengram::LayoutText {
namespace {

// The same keys, from the left to the right and from the top to the bottom,
// first without Shift, then with it.
const auto kEnglish = QString::fromUtf8(
	"`qwertyuiop[]asdfghjkl;'zxcvbnm,./"
	"~QWERTYUIOP{}ASDFGHJKL:\"ZXCVBNM<>?"
	"@#$^&|");
const auto kRussian = QString::fromUtf8(
	"ёйцукенгшщзхъфывапролджэячсмитьбю."
	"ЁЙЦУКЕНГШЩЗХЪФЫВАПРОЛДЖЭЯЧСМИТЬБЮ,"
	"\"№;:?/");
const auto kUkrainian = QString::fromUtf8(
	"'йцукенгшщзхїфівапролджєячсмитьбю."
	"~ЙЦУКЕНГШЩЗХЇФІВАПРОЛДЖЄЯЧСМИТЬБЮ,"
	"\"№;:?/");

[[nodiscard]] bool IsLatin(QChar ch) {
	return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

[[nodiscard]] bool IsCyrillic(QChar ch) {
	return (ch.script() == QChar::Script_Cyrillic) && ch.isLetter();
}

[[nodiscard]] bool Intersects(const Ranges &ranges, int from, int till) {
	return std::any_of(ranges.begin(), ranges.end(), [&](const auto &range) {
		return (range.first < till) && (range.second > from);
	});
}

[[nodiscard]] bool IsSpecial(const QString &word, bool first) {
	static const auto mention = QRegularExpression(
		u"^[@#][A-Za-z0-9_]{3,}[.,!?:;)]*$"_q);
	static const auto command = QRegularExpression(
		u"^/[A-Za-z0-9_]+(@[A-Za-z0-9_]+)?$"_q);
	return word.contains(u"://"_q)
		|| word.startsWith(u"www."_q)
		|| word.startsWith(u"t.me/"_q)
		|| mention.match(word).hasMatch()
		|| (first && command.match(word).hasMatch());
}

[[nodiscard]] QChar Replace(
		QChar ch,
		const QString &from,
		const QString &to) {
	const auto index = from.indexOf(ch);
	return (index >= 0) ? to[index] : ch;
}

struct Letters {
	int latin = 0;
	int cyrillic = 0;
};

[[nodiscard]] Letters Count(const QString &text, int from, int till) {
	auto result = Letters();
	for (auto i = from; i != till; ++i) {
		if (IsLatin(text[i])) {
			++result.latin;
		} else if (IsCyrillic(text[i])) {
			++result.cyrillic;
		}
	}
	return result;
}

} // namespace

std::optional<Run> FindRun(const QString &text, const Ranges &skip) {
	auto result = std::optional<Run>();
	auto till = int(text.size());
	while (till > 0) {
		if (text[till - 1].isSpace()) {
			--till;
			continue;
		}
		auto from = till - 1;
		while (from > 0 && !text[from - 1].isSpace()) {
			--from;
		}
		if (Intersects(skip, from, till)
			|| IsSpecial(text.mid(from, till - from), !from)) {
			break;
		}
		const auto letters = Count(text, from, till);
		const auto mixed = letters.latin && letters.cyrillic;
		if (!result) {
			if (letters.latin || letters.cyrillic) {
				result = Run{
					from,
					int(text.size()),
					letters.latin > letters.cyrillic,
				};
				if (mixed) {
					break;
				}
			}
		} else if (mixed
			|| (result->latin ? letters.cyrillic : letters.latin)) {
			break;
		} else if (letters.latin || letters.cyrillic) {
			result->from = from;
		}
		till = from;
	}
	return result;
}

std::optional<Run> WholeRun(const QString &text) {
	const auto till = int(text.size());
	const auto letters = Count(text, 0, till);
	return (letters.latin || letters.cyrillic)
		? Run{ 0, till, letters.latin > letters.cyrillic }
		: std::optional<Run>();
}

QString Convert(
		const QString &text,
		Run run,
		Layout cyrillic,
		const Ranges &skip) {
	const auto &main = (cyrillic == Layout::Ukrainian)
		? kUkrainian
		: kRussian;
	const auto &other = (cyrillic == Layout::Ukrainian)
		? kRussian
		: kUkrainian;
	auto result = text;
	for (auto i = run.from; i != run.till; ++i) {
		if (Intersects(skip, i, i + 1)) {
			continue;
		}
		const auto ch = text[i];
		if (run.latin) {
			result[i] = Replace(ch, kEnglish, main);
		} else if (IsLatin(ch)) {
			continue;
		} else {
			const auto changed = Replace(ch, main, kEnglish);
			result[i] = (changed == ch && IsCyrillic(ch))
				? Replace(ch, other, kEnglish)
				: changed;
		}
	}
	return result;
}

} // namespace Zengram::LayoutText
