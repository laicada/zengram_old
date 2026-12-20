/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class HistoryItem;
class PeerData;

namespace Api {
struct MessageToSend;
} // namespace Api

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

// Lua plugins: one .lua file each in the "plugins" folder of the working
// directory. Every plugin is off until it is turned on in
// Settings > Zengram > Plugins. The API is described in docs/plugins.md.
namespace Zengram::Plugins {

struct SettingInfo {
	QString key;
	QString type; // "bool", "text" or "number".
	QString label;
	QString description;
};

struct PluginInfo {
	QString id; // File name without ".lua".
	QString path;
	QString name;
	QString description;
	QString version;
	QString author;
	bool enabled = false;
	bool running = false;
	QString error;
	std::vector<SettingInfo> settings; // Known once the plugin runs.
};

// Called once a session is created: starts enabled plugins and passes the
// session's new messages to them.
void StartSession(not_null<Main::Session*> session);

[[nodiscard]] QString Folder();

// Scans the folder again and returns every plugin found there.
[[nodiscard]] std::vector<PluginInfo> List();
[[nodiscard]] std::optional<PluginInfo> Lookup(const QString &id);
void SetEnabled(const QString &id, bool enabled);
void Reload(const QString &id);
[[nodiscard]] int EnabledCount();
[[nodiscard]] rpl::producer<> Updates();

// Values of a plugin's own settings and data, kept in
// tdata/zengram_plugins.json.
[[nodiscard]] QVariant Value(const QString &id, const QString &key);
void SetValue(const QString &id, const QString &key, const QVariant &value);

// ApiWrap::sendMessage hook: runs ".command" messages and "send" handlers.
// Returns true when a plugin took the message and it must not be sent.
[[nodiscard]] bool HandleOutgoing(Api::MessageToSend &message);

// Messages that plugins hide from the chat (their own service messages).
[[nodiscard]] bool IsHidden(not_null<const HistoryItem*> item);

void FillChatMenu(
	not_null<PeerData*> peer,
	not_null<Window::SessionController*> controller,
	const Ui::Menu::MenuCallback &addAction);
void FillMessageMenu(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item);

} // namespace Zengram::Plugins
