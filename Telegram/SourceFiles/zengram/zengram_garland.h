/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Zengram {

// Hangs a winter garland along the top of the widget, above its content.
// The sag is in pixels for the 100% interface scale.
void AddGarland(not_null<Ui::RpWidget*> parent, int sag);

} // namespace Zengram
