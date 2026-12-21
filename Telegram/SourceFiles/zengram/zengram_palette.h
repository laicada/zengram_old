/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace style {
class palette;
} // namespace style

namespace Zengram::Palette {

// A few colors the theme editor shows. Each one moves a group of the
// ~600 palette colors, keeping their offsets from the group's main color.
enum class Role {
	Accent,
	WindowBg,
	ListBg,
	BarBg,
	Text,
	SubText,
	Link,
	InBg,
	OutBg,
	OutText,
	Time,
	Checks,
	Unread,
	UnreadMuted,
	Online,
	Selection,
	Danger,
};

struct RoleInfo {
	Role role = Role();
	const char *english = nullptr;
	const char *russian = nullptr;
};
[[nodiscard]] const std::vector<RoleInfo> &Roles();

[[nodiscard]] QColor Read(const style::palette &palette, Role role);

using Edits = base::flat_map<Role, QColor>;
void Apply(
	style::palette &result,
	const style::palette &base,
	const Edits &edits);

[[nodiscard]] QByteArray Content(const style::palette &palette);

} // namespace Zengram::Palette
