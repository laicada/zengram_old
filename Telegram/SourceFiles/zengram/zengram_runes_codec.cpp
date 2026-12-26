/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_runes_codec.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include <algorithm>

namespace Zengram::RunesCodec {
namespace {

constexpr auto kFirstRune = ushort(0x16A0);
constexpr auto kRunesCount = 64;
constexpr auto kKeySize = 32;
constexpr auto kMaxMarks = 100;
constexpr auto kMaxLength = 16 * 1024;

constexpr auto kFlagUtf8 = uchar(0x01);
constexpr auto kFlagMarks = uchar(0x02);

// In the compact text ASCII and Cyrillic take one byte, anything else is
// this byte and then the character in UTF-8.
constexpr auto kEscape = uchar(0x01);
constexpr auto kCyrillicFrom = ushort(0x0400);
constexpr auto kCyrillicTill = ushort(0x0480);

struct Format {
	uchar header = 0;
	int tag = 0;
	int salt = 0;
};
constexpr auto kOpen = Format{ .header = 0xE7, .tag = 3, .salt = 1 };
constexpr auto kSecret = Format{ .header = 0xE8, .tag = 12, .salt = 4 };

[[nodiscard]] bool IsRune(QChar ch) {
	const auto code = ch.unicode();
	return (code >= kFirstRune) && (code < kFirstRune + kRunesCount);
}

[[nodiscard]] bool IsSkipped(QChar ch) {
	return (ch == ' ') || (ch == '\n') || (ch.unicode() == 0x00A0);
}

[[nodiscard]] const uchar *Bytes(const QByteArray &data) {
	return reinterpret_cast<const uchar*>(data.constData());
}

[[nodiscard]] uchar *Bytes(QByteArray &data) {
	return reinterpret_cast<uchar*>(data.data());
}

// Everyone has this key: open runes hide the text only from other apps.
[[nodiscard]] const QByteArray &OpenKey() {
	static const auto result = [] {
		const auto name = QByteArray("Zengram open runes 1");
		auto key = QByteArray(SHA256_DIGEST_LENGTH, Qt::Uninitialized);
		SHA256(Bytes(name), size_t(name.size()), Bytes(key));
		return key;
	}();
	return result;
}

[[nodiscard]] QByteArray Hmac(const QByteArray &key, const QByteArray &data) {
	auto result = QByteArray(SHA256_DIGEST_LENGTH, Qt::Uninitialized);
	auto length = (unsigned int)(0);
	const auto success = HMAC(
		EVP_sha256(),
		key.constData(),
		int(key.size()),
		Bytes(data),
		size_t(data.size()),
		Bytes(result),
		&length);
	return (success && length == SHA256_DIGEST_LENGTH)
		? result
		: QByteArray();
}

[[nodiscard]] QByteArray ComputeTag(
		const QByteArray &key,
		const Format &format,
		const QByteArray &plain) {
	return Hmac(
		Hmac(key, "tag"),
		QByteArray(1, char(format.header)) + plain).left(format.tag);
}

[[nodiscard]] QByteArray Crypt(
		const QByteArray &key,
		const QByteArray &tag,
		const QByteArray &data) {
	const auto cipherKey = Hmac(key, "cipher");
	if (cipherKey.size() != kKeySize) {
		return QByteArray();
	}
	const auto counter = tag.leftJustified(16, '\0');
	const auto context = EVP_CIPHER_CTX_new();
	if (!context) {
		return QByteArray();
	}
	auto result = QByteArray(data.size(), Qt::Uninitialized);
	auto length = 0;
	const auto success = EVP_EncryptInit_ex(
		context,
		EVP_aes_256_ctr(),
		nullptr,
		Bytes(cipherKey),
		Bytes(counter)) == 1
		&& EVP_EncryptUpdate(
			context,
			Bytes(result),
			&length,
			Bytes(data),
			int(data.size())) == 1
		&& (length == data.size());
	EVP_CIPHER_CTX_free(context);
	return success ? result : QByteArray();
}

[[nodiscard]] QByteArray CompactText(const QString &text) {
	auto result = QByteArray();
	result.reserve(text.size() * 2);
	for (auto i = 0; i != text.size(); ++i) {
		const auto ch = text[i];
		const auto code = ch.unicode();
		if (code < 0x80 && code != kEscape) {
			result.append(char(code));
		} else if (code >= kCyrillicFrom && code < kCyrillicTill) {
			result.append(char(0x80 + (code - kCyrillicFrom)));
		} else {
			const auto pair = ch.isHighSurrogate()
				&& (i + 1 != text.size())
				&& text[i + 1].isLowSurrogate();
			result.append(char(kEscape));
			result.append(text.mid(i, pair ? 2 : 1).toUtf8());
			if (pair) {
				++i;
			}
		}
	}
	return result;
}

[[nodiscard]] std::optional<QString> ParseCompactText(
		const QByteArray &bytes) {
	auto result = QString();
	result.reserve(bytes.size());
	for (auto i = 0; i != bytes.size();) {
		const auto byte = uchar(bytes[i++]);
		if (byte >= 0x80) {
			result.append(QChar(ushort(kCyrillicFrom + (byte - 0x80))));
		} else if (byte != kEscape) {
			result.append(QChar(ushort(byte)));
		} else if (i == bytes.size()) {
			return std::nullopt;
		} else {
			const auto lead = uchar(bytes[i]);
			const auto length = (lead < 0x80)
				? 1
				: ((lead & 0xE0) == 0xC0)
				? 2
				: ((lead & 0xF0) == 0xE0)
				? 3
				: ((lead & 0xF8) == 0xF0)
				? 4
				: 0;
			if (!length || bytes.size() - i < length) {
				return std::nullopt;
			}
			result.append(QString::fromUtf8(bytes.mid(i, length)));
			i += length;
		}
	}
	return result;
}

void AppendNumber(QByteArray &to, int value) {
	auto left = uint(value);
	while (left >= 0x80) {
		to.append(char(0x80 | (left & 0x7F)));
		left >>= 7;
	}
	to.append(char(left));
}

class Reader final {
public:
	explicit Reader(QByteArray data) : _data(std::move(data)) {
	}

	[[nodiscard]] bool failed() const {
		return _failed;
	}
	[[nodiscard]] uchar byte() {
		const auto taken = bytes(1);
		return taken.isEmpty() ? uchar(0) : uchar(taken[0]);
	}
	[[nodiscard]] int number() {
		auto result = uint(0);
		for (auto shift = 0; shift != 21; shift += 7) {
			const auto part = byte();
			result |= uint(part & 0x7F) << shift;
			if (!(part & 0x80)) {
				return int(result);
			}
		}
		_failed = true;
		return 0;
	}
	[[nodiscard]] QByteArray bytes(int count) {
		if (_failed || count < 0 || _data.size() - _position < count) {
			_failed = true;
			return QByteArray();
		}
		const auto result = _data.mid(_position, count);
		_position += count;
		return result;
	}
	[[nodiscard]] QByteArray rest() {
		return bytes(int(_data.size() - _position));
	}

private:
	const QByteArray _data;
	int _position = 0;
	bool _failed = false;

};

// The text comes from another person: keep out control characters, some of
// them have a special meaning inside the app.
void CleanText(QString &text) {
	for (auto &ch : text) {
		if (ch.unicode() < 0x20 && ch != '\n') {
			ch = ' ';
		}
	}
}

[[nodiscard]] QByteArray SerializeContent(const Content &content) {
	const auto compact = CompactText(content.text);
	const auto utf8 = content.text.toUtf8();
	const auto useUtf8 = (utf8.size() < compact.size());
	const auto &text = useUtf8 ? utf8 : compact;
	const auto count = int(std::min(
		content.marks.size(),
		size_t(kMaxMarks)));

	auto result = QByteArray();
	result.append(char((useUtf8 ? kFlagUtf8 : 0) | (count ? kFlagMarks : 0)));
	if (count) {
		AppendNumber(result, int(text.size()));
	}
	result.append(text);
	if (count) {
		AppendNumber(result, count);
		for (auto i = 0; i != count; ++i) {
			const auto &mark = content.marks[i];
			const auto data = mark.data.toUtf8();
			result.append(char(mark.type));
			AppendNumber(result, mark.offset);
			AppendNumber(result, mark.length);
			AppendNumber(result, int(data.size()));
			result.append(data);
		}
	}
	return result;
}

[[nodiscard]] std::optional<Content> ParseContent(const QByteArray &bytes) {
	auto reader = Reader(bytes);
	const auto flags = reader.byte();
	const auto marked = (flags & kFlagMarks) != 0;
	const auto raw = marked ? reader.bytes(reader.number()) : reader.rest();
	if (reader.failed()) {
		return std::nullopt;
	}
	auto text = (flags & kFlagUtf8)
		? std::make_optional(QString::fromUtf8(raw))
		: ParseCompactText(raw);
	if (!text) {
		return std::nullopt;
	}
	auto result = Content{ .text = std::move(*text) };
	CleanText(result.text);
	if (result.text.trimmed().isEmpty()) {
		return std::nullopt;
	} else if (!marked) {
		return result;
	}

	const auto size = int(result.text.size());
	const auto count = std::min(reader.number(), kMaxMarks);
	auto open = std::vector<int>(); // Ends of the marks we are inside of.
	auto last = 0;
	for (auto i = 0; i != count; ++i) {
		auto mark = Mark();
		const auto type = reader.byte();
		mark.offset = reader.number();
		mark.length = reader.number();
		mark.data = QString::fromUtf8(reader.bytes(reader.number()));
		if (reader.failed()) {
			break;
		}
		const auto end = mark.offset + mark.length;
		while (!open.empty() && open.back() <= mark.offset) {
			open.pop_back();
		}
		const auto good = (type >= uchar(MarkType::Bold))
			&& (type <= uchar(MarkType::Link))
			&& (mark.length > 0)
			&& (mark.offset >= last)
			&& (end <= size)
			&& (open.empty() || end <= open.back());
		if (!good) {
			continue;
		}
		CleanText(mark.data);
		mark.type = MarkType(type);
		last = mark.offset;
		open.push_back(end);
		result.marks.push_back(std::move(mark));
	}
	return result;
}

[[nodiscard]] QString ToRunes(const QByteArray &bytes) {
	auto result = QString();
	result.reserve(bytes.size() * 8 / 5 + 4);
	auto buffer = uint(0);
	auto bits = 0;
	auto word = 0;
	auto wordLength = 4;
	const auto push = [&](uint value) {
		if (word == wordLength) {
			// Lengths of "words" depend on the runes themselves.
			result.append(' ');
			wordLength = 3 + int(value % 5);
			word = 0;
		}
		result.append(QChar(ushort(kFirstRune + value)));
		++word;
	};
	for (const auto byte : bytes) {
		buffer = (buffer << 8) | uchar(byte);
		bits += 8;
		while (bits >= 6) {
			bits -= 6;
			push((buffer >> bits) & 0x3F);
		}
		buffer &= (1U << bits) - 1;
	}
	if (bits) {
		push((buffer << (6 - bits)) & 0x3F);
	}
	return result;
}

[[nodiscard]] QByteArray FromRunes(const QString &text, int limit) {
	auto result = QByteArray();
	auto buffer = uint(0);
	auto bits = 0;
	for (const auto ch : text) {
		if (IsSkipped(ch)) {
			continue;
		} else if (!IsRune(ch)) {
			return QByteArray();
		}
		buffer = (buffer << 6) | uint(ch.unicode() - kFirstRune);
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			result.append(char((buffer >> bits) & 0xFF));
			buffer &= (1U << bits) - 1;
			if (result.size() == limit) {
				return result;
			}
		}
	}
	// What is left is padding of the last rune.
	return (bits < 6 && !buffer) ? result : QByteArray();
}

[[nodiscard]] std::optional<Content> TryDecode(
		const QByteArray &bytes,
		const Format &format,
		const QByteArray &key) {
	const auto tag = bytes.mid(1, format.tag);
	const auto plain = Crypt(key, tag, bytes.mid(1 + format.tag));
	if (plain.size() <= format.salt) {
		return std::nullopt;
	}
	const auto expected = ComputeTag(key, format, plain);
	if (expected.size() != format.tag
		|| CRYPTO_memcmp(
			expected.constData(),
			tag.constData(),
			size_t(format.tag)) != 0) {
		return std::nullopt;
	}
	return ParseContent(plain.mid(format.salt));
}

} // namespace

Kind DetectKind(const QString &text) {
	if (text.isEmpty() || !IsRune(text[0])) {
		return Kind::None;
	}
	const auto header = FromRunes(text, 1);
	return header.isEmpty()
		? Kind::None
		: (uchar(header[0]) == kOpen.header)
		? Kind::Open
		: (uchar(header[0]) == kSecret.header)
		? Kind::Secret
		: Kind::None;
}

QByteArray KeyFromWord(const QString &word, const QByteArray &chat) {
	// Both people type the word by hand, so case and spaces don't matter.
	const auto password = word.normalized(
		QString::NormalizationForm_KC
	).toCaseFolded().simplified().toUtf8();
	const auto salt = QByteArray("Zengram runes 1 ") + chat;
	if (password.isEmpty()) {
		return QByteArray();
	}
	auto result = QByteArray(kKeySize, Qt::Uninitialized);
	const auto success = EVP_PBE_scrypt(
		password.constData(),
		size_t(password.size()),
		Bytes(salt),
		size_t(salt.size()),
		32768,
		8,
		1,
		64 * 1024 * 1024,
		Bytes(result),
		size_t(result.size()));
	return (success == 1) ? result : QByteArray();
}

QString Encode(const Content &content, const QByteArray &key) {
	const auto &format = key.isEmpty() ? kOpen : kSecret;
	const auto &used = key.isEmpty() ? OpenKey() : key;
	auto plain = QByteArray(format.salt, Qt::Uninitialized);
	if (RAND_bytes(Bytes(plain), format.salt) != 1) {
		return QString();
	}
	plain.append(SerializeContent(content));
	const auto tag = ComputeTag(used, format, plain);
	const auto encrypted = Crypt(used, tag, plain);
	if (tag.size() != format.tag || encrypted.size() != plain.size()) {
		return QString();
	}
	return ToRunes(QByteArray(1, char(format.header)) + tag + encrypted);
}

std::optional<Content> Decode(
		const QString &text,
		const std::vector<QByteArray> &keys) {
	const auto kind = (text.size() > kMaxLength)
		? Kind::None
		: DetectKind(text);
	if (kind == Kind::None) {
		return std::nullopt;
	}
	const auto bytes = FromRunes(text, kMaxLength);
	if (kind == Kind::Open) {
		return TryDecode(bytes, kOpen, OpenKey());
	}
	for (const auto &key : keys) {
		if (auto result = TryDecode(bytes, kSecret, key)) {
			return result;
		}
	}
	return std::nullopt;
}

} // namespace Zengram::RunesCodec
