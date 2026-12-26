/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <optional>
#include <vector>

// The format of a message written in runes. It depends only on Qt and
// OpenSSL. Messages already sent stay in chats, so never change what is
// below: add a new header byte instead.
//
// Each rune (U+16A0..U+16DF) is six bits, spaces between them mean nothing:
//   header | tag | AES-256-CTR(salt | flags | text | marks)
// The tag is a truncated HMAC-SHA256 of the plain bytes and also the
// counter block (SIV), so there is no separate nonce to repeat.
namespace Zengram::RunesCodec {

enum class MarkType : uchar {
	Bold = 1,
	Italic = 2,
	Underline = 3,
	StrikeOut = 4,
	Code = 5,
	Pre = 6, // Data is the language.
	Blockquote = 7, // Data is "1" for a collapsed one.
	Spoiler = 8,
	Link = 9, // Data is the address.
};

struct Mark {
	MarkType type = MarkType::Bold;
	int offset = 0;
	int length = 0;
	QString data;

	friend inline bool operator==(const Mark &, const Mark &) = default;
};

struct Content {
	QString text;
	std::vector<Mark> marks; // Sorted by offset, properly nested.

	friend inline bool operator==(const Content &, const Content &) = default;
};

enum class Kind {
	None,   // Not our runes.
	Open,   // Readable in any Zengram.
	Secret, // Needs the secret word.
};

// Looks only at the beginning, so it is cheap for ordinary messages.
[[nodiscard]] Kind DetectKind(const QString &text);

// Slow on purpose. The same word gives another key in another chat.
[[nodiscard]] QByteArray KeyFromWord(
	const QString &word,
	const QByteArray &chat);

// An empty key makes an open message. Returns an empty string on failure.
[[nodiscard]] QString Encode(const Content &content, const QByteArray &key);

// Keys are needed only for a secret message, each of them is tried.
[[nodiscard]] std::optional<Content> Decode(
	const QString &text,
	const std::vector<QByteArray> &keys);

} // namespace Zengram::RunesCodec
