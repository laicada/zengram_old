/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Zengram {

// Removes metadata (EXIF with GPS and camera, XMP, IPTC, comments, PNG
// text chunks) from JPEG and PNG bytes without re-encoding the image.
// A JPEG keeps only its orientation, so that it is not shown rotated.
// Returns an empty array when the data is not JPEG or PNG, or has nothing
// to remove.
[[nodiscard]] QByteArray StripImageMetadata(const QByteArray &data);

// Reads a JPEG or PNG file and strips it, when the "clean metadata" option
// is on. Returns an empty array when nothing should change.
[[nodiscard]] QByteArray StripFileMetadata(const QString &path);

} // namespace Zengram
