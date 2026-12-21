/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Window {
class Controller;
} // namespace Window

namespace Zengram {

// The live theme editor in the right column: key colors, bubbles,
// background, ZEN effects, export and import.
void ShowThemeEditor(not_null<Window::Controller*> window);

} // namespace Zengram
