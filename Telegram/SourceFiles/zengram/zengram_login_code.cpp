/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_login_code.h"

#include <QtCore/QRegularExpression>

namespace Zengram {
namespace {

constexpr auto kMaxAfterWord = 80;
constexpr auto kMaxBeforeWord = 40;

[[nodiscard]] QString Clean(QString code) {
	return code.remove('-').remove(' ').remove(QChar(0xA0));
}

} // namespace

QString FindLoginCode(const QString &text, bool fromTelegram) {
	// Not a part of a phone, price, date, time, version or link.
	static const auto number = QRegularExpression(
		uR"((?<![\p{L}\p{N}_\-+#$€₽₴/.,]|\d:)(?:[A-Z]{1,3}\-)?(\d{3}[\- \x{A0}]\d{3}|\d{2}\-\d{3}|\d{4,8})(?![\p{L}\p{N}_]|[\-/.,:]\d|[ \x{A0}]?[$€₽₴%]|[ \x{A0}]\d))"_q,
		QRegularExpression::UseUnicodePropertiesOption);
	static const auto word = QRegularExpression(
		uR"((?<![\p{L}\p{N}\-])(код(ом|а|у)?|пароль|парол[ея]м?|пин|пин-код|code|password|passcode|otp|pin)(?![\p{L}\p{N}]))"_q,
		(QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption));
	// The password for my.telegram.org has letters.
	static const auto web = QRegularExpression(
		uR"(code:\s*\n\s*([A-Za-z0-9_\-]{8,16})\s*(\n|$))"_q,
		QRegularExpression::CaseInsensitiveOption);

	if (fromTelegram) {
		if (const auto match = web.match(text); match.hasMatch()) {
			return match.captured(1);
		}
		const auto match = number.match(text);
		return match.hasMatch() ? Clean(match.captured(1)) : QString();
	}
	auto before = QString();
	auto beforeDistance = kMaxBeforeWord + 1;
	auto words = word.globalMatch(text);
	while (words.hasNext()) {
		const auto found = words.next();
		const auto after = number.match(text, found.capturedEnd());
		if (after.hasMatch()
			&& (after.capturedStart(1) - found.capturedEnd()
				<= kMaxAfterWord)) {
			return Clean(after.captured(1));
		}
		auto numbers = number.globalMatch(text);
		while (numbers.hasNext()) {
			const auto match = numbers.next();
			const auto distance = int(
				found.capturedStart() - match.capturedEnd(1));
			if (distance < 0) {
				break;
			} else if (distance < beforeDistance) {
				beforeDistance = distance;
				before = Clean(match.captured(1));
			}
		}
	}
	return before;
}

} // namespace Zengram
