/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Ui {
class InputField;
} // namespace Ui

namespace Zengram {

// Fixes a text typed in a wrong keyboard layout by a shortcut or from the
// field's context menu. The next press brings the text back.
void InitFieldLayoutFix(not_null<Ui::InputField*> field);

} // namespace Zengram
