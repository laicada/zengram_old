/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

namespace Zengram {

// A login or confirmation code in a message, only what has to be typed:
// "12345" for "Code: 12-345". Empty if there is none. In messages from
// Telegram itself any suitable number is a code, in other ones a word like
// "code" must be near it.
[[nodiscard]] QString FindLoginCode(const QString &text, bool fromTelegram);

} // namespace Zengram
