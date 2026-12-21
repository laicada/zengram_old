/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_metadata.h"

#include "zengram/zengram_settings.h"

#include <QtCore/QFile>
#include <QtCore/QFileInfo>

namespace Zengram {
namespace {

constexpr auto kMaxFileSize = qint64(100 * 1024 * 1024);

[[nodiscard]] int ReadU16(const uchar *p, bool bigEndian) {
	return bigEndian ? ((p[0] << 8) | p[1]) : ((p[1] << 8) | p[0]);
}

[[nodiscard]] uint32 ReadU32(const uchar *p, bool bigEndian) {
	return bigEndian
		? ((uint32(p[0]) << 24) | (uint32(p[1]) << 16)
			| (uint32(p[2]) << 8) | uint32(p[3]))
		: ((uint32(p[3]) << 24) | (uint32(p[2]) << 16)
			| (uint32(p[1]) << 8) | uint32(p[0]));
}

// Orientation (tag 0x0112) from the payload of an APP1 "Exif" segment.
[[nodiscard]] int ExifOrientation(const uchar *data, int size) {
	if (size < 14 || memcmp(data, "Exif\0\0", 6) != 0) {
		return 0;
	}
	const auto tiff = data + 6;
	const auto tiffSize = size - 6;
	const auto bigEndian = (tiff[0] == 'M' && tiff[1] == 'M');
	if (!bigEndian && !(tiff[0] == 'I' && tiff[1] == 'I')) {
		return 0;
	}
	const auto ifd = ReadU32(tiff + 4, bigEndian);
	if (ifd + 2 > uint32(tiffSize)) {
		return 0;
	}
	const auto count = ReadU16(tiff + ifd, bigEndian);
	for (auto i = 0; i != count; ++i) {
		const auto entry = ifd + 2 + uint32(i) * 12;
		if (entry + 12 > uint32(tiffSize)) {
			break;
		}
		if (ReadU16(tiff + entry, bigEndian) == 0x0112) {
			const auto value = ReadU16(tiff + entry + 8, bigEndian);
			return (value >= 1 && value <= 8) ? value : 0;
		}
	}
	return 0;
}

// The smallest APP1 segment that holds only the orientation.
[[nodiscard]] QByteArray OrientationSegment(int orientation) {
	const uchar bytes[] = {
		0xFF, 0xE1, 0x00, 0x22,
		'E', 'x', 'i', 'f', 0x00, 0x00,
		'M', 'M', 0x00, 0x2A, 0x00, 0x00, 0x00, 0x08,
		0x00, 0x01, // One entry.
		0x01, 0x12, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01,
		0x00, uchar(orientation), 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00, // No next IFD.
	};
	return QByteArray(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}

[[nodiscard]] QByteArray StripJpeg(const QByteArray &data) {
	const auto p = reinterpret_cast<const uchar*>(data.constData());
	const auto size = int(data.size());
	auto kept = QByteArray();
	kept.reserve(size);
	kept.append(data.constData(), 2); // SOI.
	auto orientation = 0;
	auto removed = false;
	auto offset = 2;
	while (offset + 4 <= size) {
		if (p[offset] != 0xFF) {
			return QByteArray(); // Not what we expect: leave it as is.
		}
		const auto marker = p[offset + 1];
		if (marker == 0xFF) {
			++offset; // Fill byte.
			continue;
		} else if (marker == 0xDA || marker == 0xD9) {
			// Start of scan or end of image: the rest is image data.
			break;
		} else if ((marker >= 0xD0 && marker <= 0xD7) || marker == 0x01) {
			kept.append(data.constData() + offset, 2);
			offset += 2;
			continue;
		}
		const auto length = (p[offset + 2] << 8) | p[offset + 3];
		if (length < 2 || offset + 2 + length > size) {
			return QByteArray();
		}
		const auto payload = p + offset + 4;
		const auto payloadSize = length - 2;
		const auto drop = (marker == 0xE1) // EXIF, XMP.
			|| (marker == 0xEC) // Ducky.
			|| (marker == 0xED) // Photoshop, IPTC.
			|| (marker == 0xFE); // Comment.
		if (drop) {
			if (marker == 0xE1 && !orientation) {
				orientation = ExifOrientation(payload, payloadSize);
			}
			removed = true;
		} else {
			kept.append(data.constData() + offset, 2 + length);
		}
		offset += 2 + length;
	}
	if (!removed || offset >= size) {
		return QByteArray();
	}
	if (orientation > 1) {
		// After the JFIF segment, if there is one.
		const auto k = reinterpret_cast<const uchar*>(kept.constData());
		const auto jfif = (kept.size() > 6 && k[2] == 0xFF && k[3] == 0xE0);
		const auto at = jfif ? (4 + ((k[4] << 8) | k[5])) : 2;
		kept.insert(at, OrientationSegment(orientation));
	}
	kept.append(data.constData() + offset, size - offset);
	return kept;
}

[[nodiscard]] QByteArray StripPng(const QByteArray &data) {
	const auto p = reinterpret_cast<const uchar*>(data.constData());
	const auto size = int(data.size());
	auto kept = QByteArray();
	kept.reserve(size);
	kept.append(data.constData(), 8); // Signature.
	auto removed = false;
	auto offset = 8;
	while (offset + 12 <= size) {
		const auto length = ReadU32(p + offset, true);
		if (length > uint32(size - offset - 12)) {
			return QByteArray();
		}
		const auto type = QByteArray::fromRawData(
			data.constData() + offset + 4,
			4);
		const auto total = 12 + int(length);
		const auto drop = (type == "tEXt")
			|| (type == "zTXt")
			|| (type == "iTXt")
			|| (type == "eXIf")
			|| (type == "tIME");
		if (drop) {
			removed = true;
		} else {
			kept.append(data.constData() + offset, total);
		}
		offset += total;
		if (type == "IEND") {
			break;
		}
	}
	if (!removed) {
		return QByteArray();
	}
	if (offset < size) {
		kept.append(data.constData() + offset, size - offset);
	}
	return kept;
}

} // namespace

QByteArray StripImageMetadata(const QByteArray &data) {
	if (data.size() > 4
		&& uchar(data[0]) == 0xFF
		&& uchar(data[1]) == 0xD8) {
		return StripJpeg(data);
	} else if (data.startsWith("\x89PNG\r\n\x1A\n")) {
		return StripPng(data);
	}
	return QByteArray();
}

QByteArray StripFileMetadata(const QString &path) {
	if (!Enabled(Option::StripMetadata) || path.isEmpty()) {
		return QByteArray();
	}
	const auto info = QFileInfo(path);
	if (!info.isFile() || info.size() > kMaxFileSize) {
		return QByteArray();
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return QByteArray();
	}
	const auto head = file.peek(8);
	const auto image = (head.size() == 8)
		&& ((uchar(head[0]) == 0xFF && uchar(head[1]) == 0xD8)
			|| head.startsWith("\x89PNG\r\n\x1A\n"));
	return image ? StripImageMetadata(file.readAll()) : QByteArray();
}

} // namespace Zengram
