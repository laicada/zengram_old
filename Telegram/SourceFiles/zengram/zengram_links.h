/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

struct TextForMimeData;
struct TextWithEntities;
struct TextWithTags;

namespace Zengram {

// Clean links: removes tracking parameters like utm_source or igsh from
// the links. These return / leave everything as is when the option is off.
[[nodiscard]] QString CleanLink(const QString &url);
void CleanLinks(TextWithTags &text);
void CleanLinks(TextWithEntities &text);
void CleanLinks(TextForMimeData &text);

} // namespace Zengram
