/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Ui {
class Show;
} // namespace Ui

// Zengram's own updater. The upstream one is off in our builds
// (DESKTOP_APP_DISABLE_AUTOUPDATE), it would install plain Telegram.
// New versions come from the GitHub releases of laicada/zengram.
namespace Zengram::Updater {

enum class State {
	Idle,
	Checking,
	Latest,
	Available,
	Downloading,
	Installing,
	Failed,
};

struct Status {
	State state = State::Idle;
	QString version; // The newest release found.
	QString notes;
	int64 received = 0;
	int64 total = 0;
	QString error;
};

// The running Zengram version, like "0.1.0".
[[nodiscard]] QString CurrentVersion();

// True for the zip build, false when installed by the setup.
[[nodiscard]] bool Portable();

// Starts periodic checks (while Option::AutoUpdate is on).
// Safe to call more than once.
void Start();

// Checks right now, for the "Check for updates" button.
void Check();

// Downloads the release found and installs it, then restarts Zengram.
void Install();

[[nodiscard]] Status Current();
[[nodiscard]] rpl::producer<Status> Value();

// Available, being downloaded or installed.
[[nodiscard]] bool HasUpdate(const Status &status);
[[nodiscard]] rpl::producer<bool> HasUpdateValue();

// Short text for buttons: "Update Zengram" or the download progress.
[[nodiscard]] QString ButtonText(const Status &status);

// What happens on a click on the update button: a box with the changes
// and "Update", or nothing while it is already being downloaded.
void ShowUpdateBox(std::shared_ptr<Ui::Show> show);

} // namespace Zengram::Updater
