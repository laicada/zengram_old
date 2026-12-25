/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_palette.h"

#include "ui/style/style_core_palette.h"
#include "window/themes/window_theme_editor.h"

namespace Zengram::Palette {
namespace {

constexpr auto kAccentHueGate = 30. / 360.;
constexpr auto kAccentMinSaturation = 0.2;

struct Group {
	Role role = Role();
	std::vector<const char*> keys;
};

[[nodiscard]] const std::vector<Group> &Groups() {
	static const auto result = std::vector<Group>{
		{ Role::Accent, {
			"windowActiveTextFg",
			"activeButtonBg",
			"activeButtonBgOver",
			"activeLineFg",
			"lightButtonFg",
			"lightButtonFgOver",
			"sliderBgActive",
			"radialFg",
			"mediaPlayerActiveFg",
			"historySendIconFg",
			"historySendIconFgOver",
			"windowBgActive",
			"filterInputBorderFg",
			"historyComposeIconFgOver",
		} },
		{ Role::WindowBg, {
			"windowBg",
			"windowBgOver",
			"windowBgRipple",
			"boxBg",
			"menuBg",
			"menuBgOver",
			"menuBgRipple",
			"emojiPanBg",
			"titleBg",
			"titleBgActive",
			"mainMenuBg",
			"notificationBg",
		} },
		{ Role::ListBg, {
			"dialogsBg",
			"dialogsBgOver",
			"dialogsRippleBg",
		} },
		{ Role::BarBg, {
			"topBarBg",
			"historyComposeAreaBg",
			"historyPinnedBg",
			"historyReplyBg",
			"historyComposeButtonBg",
			"historyComposeButtonBgOver",
			"historyComposeButtonBgRipple",
		} },
		{ Role::Text, {
			"windowFg",
			"windowFgOver",
			"windowBoldFg",
			"windowBoldFgOver",
			"boxTextFg",
			"boxTitleFg",
			"contactsNameFg",
			"dialogsNameFg",
			"dialogsNameFgOver",
			"historyTextInFg",
			"historyTextInFgSelected",
			"historyComposeAreaFg",
		} },
		{ Role::SubText, {
			"windowSubTextFg",
			"windowSubTextFgOver",
			"dialogsTextFg",
			"dialogsTextFgOver",
			"dialogsDateFg",
			"dialogsDateFgOver",
			"contactsStatusFg",
			"placeholderFg",
			"menuIconFg",
			"historyComposeIconFg",
			"dialogsMenuIconFg",
		} },
		{ Role::Link, {
			"historyLinkInFg",
			"historyLinkInFgSelected",
			"historyLinkOutFg",
			"historyLinkOutFgSelected",
		} },
		{ Role::InBg, { "msgInBg", "msgInBgSelected" } },
		{ Role::OutBg, { "msgOutBg", "msgOutBgSelected" } },
		{ Role::OutText, { "historyTextOutFg", "historyTextOutFgSelected" } },
		{ Role::Time, {
			"msgInDateFg",
			"msgInDateFgSelected",
			"msgOutDateFg",
			"msgOutDateFgSelected",
		} },
		{ Role::Checks, {
			"historyOutIconFg",
			"historyOutIconFgSelected",
			"dialogsSentIconFg",
		} },
		{ Role::Unread, {
			"dialogsUnreadBg",
			"dialogsUnreadBgOver",
			"trayCounterBg",
		} },
		{ Role::UnreadMuted, {
			"dialogsUnreadBgMuted",
			"dialogsUnreadBgMutedOver",
			"trayCounterBgMute",
		} },
		{ Role::Online, { "dialogsOnlineBadgeFg", "contactsStatusFgOnline" } },
		{ Role::Selection, { "dialogsBgActive", "dialogsRippleBgActive" } },
		{ Role::Danger, {
			"attentionButtonFg",
			"attentionButtonFgOver",
			"boxTextFgError",
			"activeLineFgError",
		} },
	};
	return result;
}

[[nodiscard]] const Group &GroupFor(Role role) {
	const auto &groups = Groups();
	const auto i = ranges::find(groups, role, &Group::role);
	Assert(i != end(groups));
	return *i;
}

[[nodiscard]] int Index(const char *name) {
	return style::internal::GetPaletteIndex(QLatin1String(name));
}

[[nodiscard]] QColor At(const style::palette &palette, int index) {
	return palette.colorAtIndex(index)->c;
}

[[nodiscard]] QColor Shifted(QColor color, QColor was, QColor now) {
	const auto channel = [](int value, int from, int to) {
		return std::clamp(value + to - from, 0, 255);
	};
	return QColor(
		channel(color.red(), was.red(), now.red()),
		channel(color.green(), was.green(), now.green()),
		channel(color.blue(), was.blue(), now.blue()),
		color.alpha());
}

[[nodiscard]] QColor HueShifted(QColor color, QColor was, QColor now) {
	const auto own = color.toHsv();
	const auto from = was.toHsv();
	const auto to = now.toHsv();
	const auto ownHue = float64(own.hsvHueF());
	const auto fromHue = float64(from.hsvHueF());
	const auto toHue = float64(to.hsvHueF());
	if (own.hsvSaturationF() < kAccentMinSaturation
		|| ownHue < 0.
		|| fromHue < 0.
		|| toHue < 0.) {
		return color;
	}
	auto difference = std::abs(ownHue - fromHue);
	difference = std::min(difference, 1. - difference);
	if (difference > kAccentHueGate) {
		return color;
	}
	auto hue = ownHue + toHue - fromHue;
	hue -= std::floor(hue);
	const auto ratio = [](float64 a, float64 b) {
		return (b > 0.001) ? (a / b) : 1.;
	};
	const auto fraction = [](float a) {
		return float64(a);
	};
	const auto saturation = std::clamp(
		fraction(own.hsvSaturationF())
			* ratio(to.hsvSaturationF(), from.hsvSaturationF()),
		0.,
		1.);
	const auto value = std::clamp(
		fraction(own.valueF()) * ratio(to.valueF(), from.valueF()),
		0.,
		1.);
	return QColor::fromHsvF(hue, saturation, value, color.alphaF());
}

} // namespace

const std::vector<RoleInfo> &Roles() {
	static const auto result = std::vector<RoleInfo>{
		{ Role::Accent, "Accent", "Акцент" },
		{ Role::WindowBg, "Window background", "Фон окон и меню" },
		{ Role::ListBg, "Chat list", "Список чатов" },
		{ Role::BarBg, "Chat header and input", "Шапка и поле ввода" },
		{ Role::Text, "Text", "Основной текст" },
		{ Role::SubText, "Secondary text", "Второстепенный текст" },
		{ Role::Link, "Links", "Ссылки" },
		{ Role::InBg, "Incoming messages", "Фон входящих сообщений" },
		{ Role::OutBg, "Own messages", "Фон своих сообщений" },
		{ Role::OutText, "Outgoing text", "Текст своих" },
		{ Role::Time, "Time", "Время" },
		{ Role::Checks, "Read checks", "Галочки прочтения" },
		{ Role::Unread, "Unread counter", "Счётчик непрочитанных" },
		{ Role::UnreadMuted, "Muted counter", "Счётчик заглушённых" },
		{ Role::Online, "Online status", "Статус «в сети»" },
		{ Role::Selection, "Selected chat", "Выбранный чат" },
		{ Role::Danger, "Delete and errors", "Удаление и ошибки" },
	};
	return result;
}

QColor Read(const style::palette &palette, Role role) {
	return At(palette, Index(GroupFor(role).keys.front()));
}

void Apply(
		style::palette &result,
		const style::palette &base,
		const Edits &edits) {
	result = base;
	auto handled = base::flat_set<int>();
	for (const auto &group : Groups()) {
		for (const auto key : group.keys) {
			handled.emplace(Index(key));
		}
	}
	const auto accent = edits.find(Role::Accent);
	if (accent != end(edits)) {
		const auto was = Read(base, Role::Accent);
		const auto rows = style::main_palette::data();
		for (const auto &row : rows) {
			const auto index = style::internal::GetPaletteIndex(row.name);
			if (index < 0 || handled.contains(index)) {
				continue;
			}
			const auto color = At(base, index);
			const auto shifted = HueShifted(color, was, accent->second);
			if (shifted != color) {
				result.setColor(row.name, shifted);
			}
		}
	}
	for (const auto &[role, now] : edits) {
		const auto &group = GroupFor(role);
		const auto was = Read(base, role);
		for (const auto key : group.keys) {
			const auto color = At(base, Index(key));
			result.setColor(QLatin1String(key), Shifted(color, was, now));
		}
	}
}

QByteArray Content(const style::palette &palette) {
	auto result = QByteArray();
	const auto rows = style::main_palette::data();
	result.reserve(rows.size() * 32);
	for (const auto &row : rows) {
		const auto index = style::internal::GetPaletteIndex(row.name);
		Assert(index >= 0);
		result.append(row.name.data(), row.name.size());
		result.append(": ");
		result.append(
			Window::Theme::ColorHexString(palette.colorAtIndex(index)->c));
		result.append(";\n");
	}
	return result;
}

} // namespace Zengram::Palette
