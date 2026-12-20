/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_plugins.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "settings.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_settings.h"

#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QDir>
#include <QtCore/QSet>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QRegularExpression>

#include <deque>

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

namespace Zengram::Plugins {
namespace {

constexpr auto kMaxMemory = std::size_t(64 * 1024 * 1024);
constexpr auto kMaxCallTime = crl::time(3000);
constexpr auto kHookCount = 10000;
constexpr auto kErrorToastDelay = crl::time(5000);
constexpr auto kMinTimer = crl::time(100);
constexpr auto kChannelShift = int64(1000000000000);
constexpr auto kSendPerChatDelay = crl::time(1000);
constexpr auto kSendWindow = crl::time(60 * 1000);
constexpr auto kSendPerWindow = 20;

class Plugin;

struct MessageData {
	uint64 account = 0;
	int64 chat = 0;
	QString chatName;
	QString chatType;
	int64 sender = 0;
	QString senderName;
	int64 id = 0;
	int64 replyTo = 0;
	QString text;
	bool out = false;
	bool media = false;
	TimeId date = 0;
};

struct ChatData {
	uint64 account = 0;
	int64 chat = 0;
	QString name;
	QString type;
};

class GridWidget final : public Ui::RpWidget {
public:
	GridWidget(QWidget *parent, Fn<void(int, int)> clicked);

	void update(int rows, int cols, QStringList cells, QSet<int> marked, bool checkered);

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

private:
	Fn<void(int, int)> _clicked;
	int _rows = 3;
	int _cols = 3;
	QStringList _cells;
	QSet<int> _marked;
	bool _checkered = false;

};

struct Grid {
	QPointer<Ui::GenericBox> box;
	QPointer<GridWidget> widget;
	std::shared_ptr<rpl::variable<QString>> title;
	std::shared_ptr<rpl::variable<QString>> status;
	int rows = 3;
	int cols = 3;
	QStringList cells;
	QSet<int> marked;
	bool checkered = false;
	int clickRef = LUA_NOREF;
	int closeRef = LUA_NOREF;
	std::vector<int> buttonRefs;
};

class Plugin final : public base::has_weak_ptr {
public:
	Plugin(QString id, QString path);
	~Plugin();

	[[nodiscard]] bool start();
	[[nodiscard]] const QString &id() const {
		return _id;
	}
	[[nodiscard]] const QString &error() const {
		return _error;
	}
	[[nodiscard]] const std::vector<SettingInfo> &settings() const {
		return _settings;
	}

	void dispatchMessage(const MessageData &data);
	[[nodiscard]] std::optional<QString> dispatchSend(
		const ChatData &chat,
		const QString &text,
		bool *cancel);
	[[nodiscard]] bool runCommand(
		const QString &name,
		const QString &args,
		const ChatData &chat);
	[[nodiscard]] bool hasCommand(const QString &name) const;
	[[nodiscard]] bool hides(const QString &text) const;
	void fillChatMenu(
		const ChatData &chat,
		const Ui::Menu::MenuCallback &addAction);
	void fillMessageMenu(
		not_null<Ui::PopupMenu*> menu,
		const MessageData &data);

	static Plugin *From(lua_State *L);
	static void *Allocate(void *ud, void *ptr, size_t osize, size_t nsize);
	static void Hook(lua_State *L, lua_Debug *ar);

	int on(lua_State *L);
	int command(lua_State *L);
	int menu(lua_State *L, bool message);
	int setting(lua_State *L);
	int timer(lua_State *L, bool repeat);
	int cancel(lua_State *L);
	int hidePrefix(lua_State *L);
	int grid(lua_State *L);
	int gridUpdate(lua_State *L);
	int gridClose(lua_State *L);

	[[nodiscard]] QString name() const;

private:
	[[nodiscard]] bool call(int nargs, int nresults);
	void fail(const QString &error);
	void pushRef(int ref);
	void unref(int &ref);
	void closeGrid(int id, bool notify);
	void applyGridSpec(Grid &grid, int index);

	QString _id;
	QString _path;
	QString _error;
	lua_State *_lua = nullptr;
	std::size_t _memory = 0;
	crl::time _callStarted = 0;
	int _depth = 0;
	crl::time _lastErrorToast = 0;

	base::flat_map<QString, std::vector<int>> _handlers;
	struct Command {
		QString description;
		int ref = LUA_NOREF;
	};
	base::flat_map<QString, Command> _commands;
	struct MenuItem {
		QString label;
		int ref = LUA_NOREF;
	};
	std::vector<MenuItem> _chatMenu;
	std::vector<MenuItem> _messageMenu;
	std::vector<QString> _hidePrefixes;
	std::vector<SettingInfo> _settings;
	struct Timer {
		std::unique_ptr<base::Timer> timer;
		int ref = LUA_NOREF;
		bool repeat = false;
	};
	base::flat_map<int, Timer> _timers;
	base::flat_map<int, Grid> _grids;
	int _nextId = 0;

};

struct State {
	bool loaded = false;
	bool quitting = false;
	base::flat_set<QString> enabled;
	QJsonObject values;
	std::vector<std::unique_ptr<Plugin>> running;
	base::flat_map<QString, QString> errors;
	rpl::event_stream<> updates;
	base::flat_set<not_null<Main::Session*>> sessions;
	Main::Session *current = nullptr;
	bool sendingFromPlugin = false;
	bool started = false;
	std::deque<crl::time> sent;
	base::flat_map<std::pair<uint64, int64>, crl::time> lastSentToChat;
};

[[nodiscard]] State &Instance() {
	static auto result = State();
	return result;
}

[[nodiscard]] QString StatePath() {
	return cWorkingDir() + u"tdata/zengram_plugins.json"_q;
}

void Load(State &state) {
	state.loaded = true;
	auto file = QFile(StatePath());
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto object = QJsonDocument::fromJson(file.readAll()).object();
	for (const auto &value : object.value(u"enabled"_q).toArray()) {
		state.enabled.emplace(value.toString());
	}
	state.values = object.value(u"values"_q).toObject();
}

[[nodiscard]] State &Loaded() {
	auto &state = Instance();
	if (!state.loaded) {
		Load(state);
	}
	return state;
}

void Save() {
	const auto &state = Loaded();
	auto enabled = QJsonArray();
	for (const auto &id : state.enabled) {
		enabled.push_back(id);
	}
	auto object = QJsonObject();
	object.insert(u"enabled"_q, enabled);
	object.insert(u"values"_q, state.values);
	auto file = QSaveFile(StatePath());
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
		file.commit();
	}
}

[[nodiscard]] int64 ApiId(not_null<PeerData*> peer) {
	if (peer->isUser()) {
		return int64(peerToUser(peer->id).bare);
	} else if (peer->isChat()) {
		return -int64(peerToChat(peer->id).bare);
	}
	return -(kChannelShift + int64(peerToChannel(peer->id).bare));
}

[[nodiscard]] PeerId PeerFromApiId(int64 id) {
	if (id > 0) {
		return peerFromUser(UserId(BareId(id)));
	} else if (id > -kChannelShift) {
		return peerFromChat(ChatId(BareId(-id)));
	}
	return peerFromChannel(ChannelId(BareId(-id - kChannelShift)));
}

[[nodiscard]] QString ChatType(not_null<PeerData*> peer) {
	if (const auto user = peer->asUser()) {
		return user->isBot() ? u"bot"_q : u"user"_q;
	} else if (peer->isBroadcast()) {
		return u"channel"_q;
	}
	return u"group"_q;
}

[[nodiscard]] uint64 AccountId(not_null<Main::Session*> session) {
	return session->userId().bare;
}

[[nodiscard]] ChatData Chat(not_null<PeerData*> peer) {
	return {
		.account = AccountId(&peer->session()),
		.chat = ApiId(peer),
		.name = peer->name(),
		.type = ChatType(peer),
	};
}

[[nodiscard]] MessageData Message(not_null<HistoryItem*> item) {
	const auto peer = item->history()->peer;
	const auto from = item->from();
	return {
		.account = AccountId(&peer->session()),
		.chat = ApiId(peer),
		.chatName = peer->name(),
		.chatType = ChatType(peer),
		.sender = ApiId(from),
		.senderName = from->name(),
		.id = int64(item->id.bare),
		.replyTo = int64(item->replyToId().bare),
		.text = item->originalText().text,
		.out = item->out(),
		.media = (item->media() != nullptr),
		.date = item->date(),
	};
}

[[nodiscard]] Main::Session *SessionById(uint64 id) {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			if (!id || AccountId(session) == id) {
				return session;
			}
		}
	}
	return nullptr;
}

[[nodiscard]] Main::Session *DefaultSession() {
	auto &state = Instance();
	if (state.current && state.sessions.contains(state.current)) {
		return state.current;
	} else if (Core::App().domain().started()) {
		if (const auto session = Core::App().activeAccount().maybeSession()) {
			return session;
		}
	}
	return SessionById(0);
}

class CurrentSession final {
public:
	explicit CurrentSession(Main::Session *session)
	: _previous(std::exchange(Instance().current, session)) {
	}
	~CurrentSession() {
		Instance().current = _previous;
	}

private:
	Main::Session *_previous = nullptr;

};

void ShowToast(const QString &text) {
	if (const auto window = Core::App().activePrimaryWindow()) {
		window->uiShow()->showToast(text);
	}
}

[[nodiscard]] QString ToString(lua_State *L, int index) {
	size_t length = 0;
	const auto data = luaL_tolstring(L, index, &length);
	const auto result = QString::fromUtf8(data, int(length));
	lua_pop(L, 1);
	return result;
}

[[nodiscard]] QString CheckString(lua_State *L, int index) {
	size_t length = 0;
	const auto data = luaL_checklstring(L, index, &length);
	return QString::fromUtf8(data, int(length));
}

void PushString(lua_State *L, const QString &text) {
	const auto utf8 = text.toUtf8();
	lua_pushlstring(L, utf8.constData(), utf8.size());
}

void SetField(lua_State *L, const char *key, const QString &value) {
	PushString(L, value);
	lua_setfield(L, -2, key);
}

void SetField(lua_State *L, const char *key, int64 value) {
	lua_pushinteger(L, lua_Integer(value));
	lua_setfield(L, -2, key);
}

void SetBoolField(lua_State *L, const char *key, bool value) {
	lua_pushboolean(L, value ? 1 : 0);
	lua_setfield(L, -2, key);
}

void PushChat(lua_State *L, const ChatData &data) {
	lua_createtable(L, 0, 4);
	SetField(L, "account", int64(data.account));
	SetField(L, "id", data.chat);
	SetField(L, "name", data.name);
	SetField(L, "type", data.type);
}

void PushMessage(lua_State *L, const MessageData &data) {
	lua_createtable(L, 0, 12);
	SetField(L, "account", int64(data.account));
	SetField(L, "chat", data.chat);
	SetField(L, "chat_name", data.chatName);
	SetField(L, "chat_type", data.chatType);
	SetField(L, "sender", data.sender);
	SetField(L, "sender_name", data.senderName);
	SetField(L, "id", data.id);
	if (data.replyTo) {
		SetField(L, "reply_to", data.replyTo);
	}
	SetField(L, "text", data.text);
	SetBoolField(L, "out", data.out);
	SetBoolField(L, "media", data.media);
	SetField(L, "date", int64(data.date));
}

void PushVariant(lua_State *L, const QVariant &value) {
	switch (value.typeId()) {
	case QMetaType::Bool: lua_pushboolean(L, value.toBool() ? 1 : 0); break;
	case QMetaType::Int:
	case QMetaType::LongLong:
		lua_pushinteger(L, lua_Integer(value.toLongLong()));
		break;
	case QMetaType::Double: {
		const auto number = value.toDouble();
		const auto integer = qint64(number);
		if (double(integer) == number) {
			lua_pushinteger(L, lua_Integer(integer));
		} else {
			lua_pushnumber(L, number);
		}
	} break;
	case QMetaType::QString: PushString(L, value.toString()); break;
	default: lua_pushnil(L); break;
	}
}

[[nodiscard]] QVariant ToVariant(lua_State *L, int index) {
	switch (lua_type(L, index)) {
	case LUA_TBOOLEAN: return bool(lua_toboolean(L, index));
	case LUA_TNUMBER: return lua_isinteger(L, index)
		? QVariant(qint64(lua_tointeger(L, index)))
		: QVariant(double(lua_tonumber(L, index)));
	case LUA_TSTRING: return CheckString(L, index);
	}
	return QVariant();
}

[[nodiscard]] QString FieldString(lua_State *L, int table, const char *key) {
	lua_getfield(L, table, key);
	const auto result = lua_isstring(L, -1)
		? ToString(L, -1)
		: QString();
	lua_pop(L, 1);
	return result;
}

[[nodiscard]] std::optional<int64> FieldInteger(
		lua_State *L,
		int table,
		const char *key) {
	lua_getfield(L, table, key);
	auto result = std::optional<int64>();
	if (lua_isinteger(L, -1)) {
		result = int64(lua_tointeger(L, -1));
	} else if (lua_isnumber(L, -1)) {
		result = int64(lua_tonumber(L, -1));
	}
	lua_pop(L, 1);
	return result;
}

[[nodiscard]] bool FieldBool(lua_State *L, int table, const char *key) {
	lua_getfield(L, table, key);
	const auto result = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return result;
}

// Telegram limits how fast messages may be sent: plugins get at most one
// message a second to a chat and twenty a minute in all.
[[nodiscard]] bool AllowSend(not_null<Main::Session*> session, int64 chat) {
	auto &state = Instance();
	const auto now = crl::now();
	while (!state.sent.empty() && now - state.sent.front() >= kSendWindow) {
		state.sent.pop_front();
	}
	const auto key = std::make_pair(AccountId(session), chat);
	const auto i = state.lastSentToChat.find(key);
	if (int(state.sent.size()) >= kSendPerWindow
		|| (i != end(state.lastSentToChat)
			&& now - i->second < kSendPerChatDelay)) {
		LOG(("Zengram plugins: a message to %1 was dropped by the limit."
			).arg(chat));
		return false;
	}
	state.sent.push_back(now);
	state.lastSentToChat[key] = now;
	return true;
}

bool SendText(
		Main::Session *session,
		int64 chat,
		const QString &text,
		int64 replyTo,
		bool silent) {
	if (!session || text.isEmpty() || !AllowSend(session, chat)) {
		return false;
	}
	const auto peer = session->data().peerLoaded(PeerFromApiId(chat));
	if (!peer) {
		return false;
	}
	const auto history = session->data().history(peer);
	auto options = Api::SendOptions();
	if (silent) {
		options.silent = true;
	}
	auto action = Api::SendAction(history, options);
	action.clearDraft = false;
	if (replyTo) {
		action.replyTo.messageId = FullMsgId(peer->id, MsgId(replyTo));
	}
	auto message = Api::MessageToSend(action);
	message.textWithTags = { text };
	auto &state = Instance();
	state.sendingFromPlugin = true;
	session->api().sendMessage(std::move(message));
	state.sendingFromPlugin = false;
	return true;
}

[[nodiscard]] QString ScriptHeader(const QString &path, const char *key) {
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return QString();
	}
	const auto prefix = QString::fromLatin1(key) + ':';
	while (!file.atEnd()) {
		const auto line = QString::fromUtf8(file.readLine()).trimmed();
		if (!line.startsWith(u"--"_q)) {
			if (line.isEmpty()) {
				continue;
			}
			break;
		}
		const auto text = line.mid(2).trimmed();
		if (text.startsWith(prefix, Qt::CaseInsensitive)) {
			return text.mid(prefix.size()).trimmed();
		}
	}
	return QString();
}

[[nodiscard]] PluginInfo ReadInfo(const QFileInfo &file) {
	const auto path = file.absoluteFilePath();
	const auto id = file.completeBaseName();
	const auto name = ScriptHeader(path, "name");
	return {
		.id = id,
		.path = path,
		.name = name.isEmpty() ? id : name,
		.description = ScriptHeader(path, "description"),
		.version = ScriptHeader(path, "version"),
		.author = ScriptHeader(path, "author"),
	};
}

[[nodiscard]] Plugin *Running(const QString &id) {
	for (const auto &plugin : Instance().running) {
		if (plugin->id() == id) {
			return plugin.get();
		}
	}
	return nullptr;
}

void Stop(const QString &id) {
	auto &running = Instance().running;
	for (auto i = begin(running); i != end(running); ++i) {
		if ((*i)->id() == id) {
			auto plugin = std::move(*i);
			running.erase(i);
			plugin = nullptr;
			return;
		}
	}
}

void Start(const QString &id) {
	auto &state = Loaded();
	Stop(id);
	state.errors.remove(id);
	const auto path = QDir(Folder()).filePath(id + u".lua"_q);
	if (!QFile::exists(path)) {
		return;
	}
	auto plugin = std::make_unique<Plugin>(id, path);
	const auto raw = plugin.get();
	state.running.push_back(std::move(plugin));
	if (!raw->start()) {
		state.errors[id] = raw->error();
		Stop(id);
	}
}

void StartEnabled() {
	auto &state = Loaded();
	if (state.started) {
		return;
	}
	state.started = true;
	QObject::connect(qApp, &QCoreApplication::aboutToQuit, [] {
		auto &state = Instance();
		state.quitting = true;
		base::take(state.running);
	});
	for (const auto &id : state.enabled) {
		Start(id);
	}
}

GridWidget::GridWidget(QWidget *parent, Fn<void(int, int)> clicked)
: RpWidget(parent)
, _clicked(std::move(clicked)) {
	setCursor(style::cur_pointer);
}

void GridWidget::update(
		int rows,
		int cols,
		QStringList cells,
		QSet<int> marked,
		bool checkered) {
	const auto resize = (_rows != rows) || (_cols != cols);
	_rows = rows;
	_cols = cols;
	_cells = std::move(cells);
	_marked = std::move(marked);
	_checkered = checkered;
	if (resize && width() > 0) {
		resizeToWidth(width());
	}
	RpWidget::update();
}

int GridWidget::resizeGetHeight(int newWidth) {
	return (newWidth / _cols) * _rows;
}

void GridWidget::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto cell = width() / _cols;
	const auto left = (width() - cell * _cols) / 2;
	p.setFont(style::font(cell * 3 / 5, 0, 0));
	for (auto row = 0; row != _rows; ++row) {
		for (auto col = 0; col != _cols; ++col) {
			const auto index = row * _cols + col;
			const auto rect = QRect(
				left + col * cell,
				row * cell,
				cell,
				cell);
			const auto dark = _checkered && ((row + col) % 2);
			p.fillRect(rect, _marked.contains(index)
				? st::lightButtonBgOver
				: dark
				? st::windowBgRipple
				: st::windowBgOver);
			if (!_checkered) {
				p.setPen(st::windowBg);
				p.drawRect(rect);
			}
			if (index < _cells.size() && !_cells[index].isEmpty()) {
				p.setPen(st::windowFg);
				p.drawText(rect, Qt::AlignCenter, _cells[index]);
			}
		}
	}
}

void GridWidget::mousePressEvent(QMouseEvent *e) {
	const auto cell = width() / _cols;
	const auto left = (width() - cell * _cols) / 2;
	const auto position = e->pos();
	if (!cell || position.x() < left) {
		return;
	}
	const auto col = (position.x() - left) / cell;
	const auto row = position.y() / cell;
	if (row >= 0 && row < _rows && col >= 0 && col < _cols) {
		_clicked(row + 1, col + 1);
	}
}

Plugin::Plugin(QString id, QString path)
: _id(std::move(id))
, _path(std::move(path)) {
}

Plugin::~Plugin() {
	for (auto &[id, grid] : base::take(_grids)) {
		if (grid.box) {
			grid.box->closeBox();
		}
	}
	_timers.clear();
	if (_lua) {
		lua_close(_lua);
	}
}

QString Plugin::name() const {
	const auto result = ScriptHeader(_path, "name");
	return result.isEmpty() ? _id : result;
}

Plugin *Plugin::From(lua_State *L) {
	return *static_cast<Plugin**>(lua_getextraspace(L));
}

void *Plugin::Allocate(void *ud, void *ptr, size_t osize, size_t nsize) {
	const auto plugin = static_cast<Plugin*>(ud);
	const auto old = ptr ? osize : 0;
	if (!nsize) {
		plugin->_memory -= old;
		free(ptr);
		return nullptr;
	} else if (nsize > old && plugin->_memory - old + nsize > kMaxMemory) {
		return nullptr;
	}
	const auto result = realloc(ptr, nsize);
	if (result) {
		plugin->_memory = plugin->_memory - old + nsize;
	}
	return result;
}

void Plugin::Hook(lua_State *L, lua_Debug *ar) {
	const auto plugin = From(L);
	if (plugin->_callStarted
		&& crl::now() - plugin->_callStarted > kMaxCallTime) {
		luaL_error(L, "the plugin took too long and was stopped");
	}
}

template <int (Plugin::*Method)(lua_State*)>
int Call(lua_State *L) {
	return (Plugin::From(L)->*Method)(L);
}

int ApiMenuChat(lua_State *L) {
	return Plugin::From(L)->menu(L, false);
}

int ApiMenuMessage(lua_State *L) {
	return Plugin::From(L)->menu(L, true);
}

int ApiAfter(lua_State *L) {
	return Plugin::From(L)->timer(L, false);
}

int ApiEvery(lua_State *L) {
	return Plugin::From(L)->timer(L, true);
}

int ApiSend(lua_State *L) {
	const auto chat = int64(luaL_checkinteger(L, 1));
	const auto text = CheckString(L, 2);
	auto replyTo = int64();
	auto silent = false;
	auto session = DefaultSession();
	if (lua_istable(L, 3)) {
		replyTo = FieldInteger(L, 3, "reply_to").value_or(0);
		silent = FieldBool(L, 3, "silent");
		if (const auto account = FieldInteger(L, 3, "account")) {
			session = SessionById(uint64(*account));
		}
	}
	lua_pushboolean(L, SendText(session, chat, text, replyTo, silent));
	return 1;
}

int ApiReply(lua_State *L) {
	luaL_checktype(L, 1, LUA_TTABLE);
	const auto text = CheckString(L, 2);
	const auto chat = FieldInteger(L, 1, "chat").value_or(0);
	const auto id = FieldInteger(L, 1, "id").value_or(0);
	const auto account = FieldInteger(L, 1, "account").value_or(0);
	const auto session = account
		? SessionById(uint64(account))
		: DefaultSession();
	lua_pushboolean(L, SendText(session, chat, text, id, false));
	return 1;
}

int ApiChat(lua_State *L) {
	const auto chat = int64(luaL_checkinteger(L, 1));
	const auto account = lua_isinteger(L, 2)
		? uint64(lua_tointeger(L, 2))
		: uint64();
	const auto session = account ? SessionById(account) : DefaultSession();
	const auto peer = session
		? session->data().peerLoaded(PeerFromApiId(chat))
		: nullptr;
	if (!peer) {
		lua_pushnil(L);
	} else {
		PushChat(L, Chat(peer));
	}
	return 1;
}

int ApiMe(lua_State *L) {
	const auto account = lua_isinteger(L, 1)
		? uint64(lua_tointeger(L, 1))
		: uint64();
	const auto session = account ? SessionById(account) : DefaultSession();
	if (!session) {
		lua_pushnil(L);
	} else {
		PushChat(L, Chat(session->user()));
	}
	return 1;
}

int ApiToast(lua_State *L) {
	ShowToast(ToString(L, 1));
	return 0;
}

int ApiLog(lua_State *L) {
	auto parts = QStringList();
	for (auto i = 1, count = lua_gettop(L); i <= count; ++i) {
		parts.push_back(ToString(L, i));
	}
	LOG(("Zengram plugin %1: %2"
		).arg(Plugin::From(L)->id()
		).arg(parts.join(' ')));
	return 0;
}

int ApiGet(lua_State *L) {
	PushVariant(L, Value(Plugin::From(L)->id(), CheckString(L, 1)));
	return 1;
}

int ApiSet(lua_State *L) {
	SetValue(Plugin::From(L)->id(), CheckString(L, 1), ToVariant(L, 2));
	return 0;
}

int ApiNow(lua_State *L) {
	lua_pushinteger(L, lua_Integer(base::unixtime::now()));
	return 1;
}

bool Plugin::start() {
	_lua = lua_newstate(&Plugin::Allocate, this);
	if (!_lua) {
		_error = u"Not enough memory."_q;
		return false;
	}
	const auto L = _lua;
	*static_cast<Plugin**>(lua_getextraspace(L)) = this;
	lua_sethook(L, &Plugin::Hook, LUA_MASKCOUNT, kHookCount);

	const auto open = [&](const char *name, lua_CFunction function) {
		luaL_requiref(L, name, function, 1);
		lua_pop(L, 1);
	};
	open(LUA_GNAME, luaopen_base);
	open(LUA_COLIBNAME, luaopen_coroutine);
	open(LUA_TABLIBNAME, luaopen_table);
	open(LUA_STRLIBNAME, luaopen_string);
	open(LUA_MATHLIBNAME, luaopen_math);
	open(LUA_UTF8LIBNAME, luaopen_utf8);
	open(LUA_OSLIBNAME, luaopen_os);

	for (const auto name : { "dofile", "loadfile", "load", "collectgarbage" }) {
		lua_pushnil(L);
		lua_setglobal(L, name);
	}
	lua_getglobal(L, LUA_OSLIBNAME);
	for (const auto name : {
		"execute",
		"exit",
		"getenv",
		"remove",
		"rename",
		"setlocale",
		"tmpname",
	}) {
		lua_pushnil(L);
		lua_setfield(L, -2, name);
	}
	lua_pop(L, 1);

	static const auto functions = std::array{
		luaL_Reg{ "on", &Call<&Plugin::on> },
		luaL_Reg{ "command", &Call<&Plugin::command> },
		luaL_Reg{ "chat_menu", &ApiMenuChat },
		luaL_Reg{ "message_menu", &ApiMenuMessage },
		luaL_Reg{ "setting", &Call<&Plugin::setting> },
		luaL_Reg{ "after", &ApiAfter },
		luaL_Reg{ "every", &ApiEvery },
		luaL_Reg{ "cancel", &Call<&Plugin::cancel> },
		luaL_Reg{ "hide_prefix", &Call<&Plugin::hidePrefix> },
		luaL_Reg{ "grid", &Call<&Plugin::grid> },
		luaL_Reg{ "grid_update", &Call<&Plugin::gridUpdate> },
		luaL_Reg{ "grid_close", &Call<&Plugin::gridClose> },
		luaL_Reg{ "send", &ApiSend },
		luaL_Reg{ "reply", &ApiReply },
		luaL_Reg{ "chat", &ApiChat },
		luaL_Reg{ "me", &ApiMe },
		luaL_Reg{ "toast", &ApiToast },
		luaL_Reg{ "log", &ApiLog },
		luaL_Reg{ "get", &ApiGet },
		luaL_Reg{ "set", &ApiSet },
		luaL_Reg{ "now", &ApiNow },
		luaL_Reg{ nullptr, nullptr },
	};
	lua_newtable(L);
	luaL_setfuncs(L, functions.data(), 0);
	PushString(L, _id);
	lua_setfield(L, -2, "id");
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "api");
	lua_setglobal(L, "zengram");
	lua_pushcfunction(L, &ApiLog);
	lua_setglobal(L, "print");

	auto file = QFile(_path);
	if (!file.open(QIODevice::ReadOnly)) {
		_error = u"Can't read the file."_q;
		return false;
	}
	const auto code = file.readAll();
	const auto chunk = ('@' + QFileInfo(_path).fileName()).toUtf8();
	if (luaL_loadbufferx(
			L,
			code.constData(),
			code.size(),
			chunk.constData(),
			"t") != LUA_OK) {
		_error = ToString(L, -1);
		lua_pop(L, 1);
		return false;
	}
	if (!call(0, 0)) {
		return false;
	}
	return true;
}

bool Plugin::call(int nargs, int nresults) {
	if (!_depth++) {
		_callStarted = crl::now();
	}
	const auto result = lua_pcall(_lua, nargs, nresults, 0);
	if (!--_depth) {
		_callStarted = 0;
	}
	if (result != LUA_OK) {
		fail(ToString(_lua, -1));
		lua_pop(_lua, 1);
		return false;
	}
	return true;
}

void Plugin::fail(const QString &error) {
	_error = error;
	LOG(("Zengram plugin %1 error: %2").arg(_id).arg(error));
	const auto now = crl::now();
	if (!_lastErrorToast || now - _lastErrorToast > kErrorToastDelay) {
		_lastErrorToast = now;
		ShowToast(Tr("Plugin \"%1\": %2", "Плагин «%1»: %2"
			).arg(name()
			).arg(error));
	}
	Instance().errors[_id] = error;
	Instance().updates.fire({});
}

void Plugin::pushRef(int ref) {
	lua_rawgeti(_lua, LUA_REGISTRYINDEX, ref);
}

void Plugin::unref(int &ref) {
	if (ref != LUA_NOREF && ref != LUA_REFNIL) {
		luaL_unref(_lua, LUA_REGISTRYINDEX, ref);
	}
	ref = LUA_NOREF;
}

int Plugin::on(lua_State *L) {
	const auto event = CheckString(L, 1);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	if (event != u"message"_q && event != u"send"_q) {
		return luaL_error(L, "unknown event: %s", event.toUtf8().constData());
	}
	lua_pushvalue(L, 2);
	_handlers[event].push_back(luaL_ref(L, LUA_REGISTRYINDEX));
	return 0;
}

int Plugin::command(lua_State *L) {
	const auto name = CheckString(L, 1).toLower();
	const auto description = lua_isstring(L, 2)
		? ToString(L, 2)
		: QString();
	const auto function = lua_isfunction(L, 2) ? 2 : 3;
	luaL_checktype(L, function, LUA_TFUNCTION);
	static const auto valid = QRegularExpression(u"^[a-z0-9_]+$"_q);
	if (!valid.match(name).hasMatch()) {
		return luaL_error(L, "bad command name: %s", name.toUtf8().constData());
	}
	lua_pushvalue(L, function);
	auto &entry = _commands[name];
	unref(entry.ref);
	entry = { description, luaL_ref(L, LUA_REGISTRYINDEX) };
	return 0;
}

int Plugin::menu(lua_State *L, bool message) {
	const auto label = CheckString(L, 1);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	lua_pushvalue(L, 2);
	auto &list = message ? _messageMenu : _chatMenu;
	list.push_back({ label, luaL_ref(L, LUA_REGISTRYINDEX) });
	return 0;
}

int Plugin::setting(lua_State *L) {
	const auto key = CheckString(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	auto info = SettingInfo{
		.key = key,
		.type = FieldString(L, 2, "type"),
		.label = FieldString(L, 2, "label"),
		.description = FieldString(L, 2, "description"),
	};
	if (info.type != u"bool"_q && info.type != u"number"_q) {
		info.type = u"text"_q;
	}
	if (info.label.isEmpty()) {
		info.label = key;
	}
	lua_getfield(L, 2, "default");
	const auto byDefault = ToVariant(L, -1);
	lua_pop(L, 1);
	if (!Value(_id, key).isValid() && byDefault.isValid()) {
		SetValue(_id, key, byDefault);
	}
	_settings.erase(ranges::remove(_settings, key, &SettingInfo::key), end(_settings));
	_settings.push_back(std::move(info));
	return 0;
}

int Plugin::timer(lua_State *L, bool repeat) {
	const auto seconds = luaL_checknumber(L, 1);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	const auto delay = std::max(crl::time(seconds * 1000.), kMinTimer);
	const auto id = ++_nextId;
	lua_pushvalue(L, 2);
	auto &entry = _timers[id];
	entry.ref = luaL_ref(L, LUA_REGISTRYINDEX);
	entry.repeat = repeat;
	entry.timer = std::make_unique<base::Timer>([=] {
		const auto i = _timers.find(id);
		if (i == end(_timers)) {
			return;
		}
		const auto ref = i->second.ref;
		const auto once = !i->second.repeat;
		pushRef(ref);
		if (once) {
			crl::on_main(this, [=] {
				const auto i = _timers.find(id);
				if (i != end(_timers)) {
					unref(i->second.ref);
					_timers.erase(i);
				}
			});
		}
		call(0, 0);
	});
	if (repeat) {
		entry.timer->callEach(delay);
	} else {
		entry.timer->callOnce(delay);
	}
	lua_pushinteger(L, id);
	return 1;
}

int Plugin::cancel(lua_State *L) {
	const auto id = int(luaL_checkinteger(L, 1));
	const auto i = _timers.find(id);
	if (i != end(_timers)) {
		i->second.timer->cancel();
		i->second.repeat = false;
		crl::on_main(this, [=] {
			const auto i = _timers.find(id);
			if (i != end(_timers)) {
				unref(i->second.ref);
				_timers.erase(i);
			}
		});
	}
	return 0;
}

int Plugin::hidePrefix(lua_State *L) {
	const auto prefix = CheckString(L, 1);
	if (prefix.isEmpty()) {
		return luaL_error(L, "empty prefix");
	}
	_hidePrefixes.push_back(prefix);
	return 0;
}

void Plugin::applyGridSpec(Grid &grid, int index) {
	const auto L = _lua;
	const auto title = FieldString(L, index, "title");
	if (!title.isEmpty()) {
		*grid.title = title;
	}
	lua_getfield(L, index, "status");
	if (!lua_isnil(L, -1)) {
		*grid.status = ToString(L, -1);
	}
	lua_pop(L, 1);
	const auto rows = std::clamp(
		int(FieldInteger(L, index, "rows").value_or(grid.rows)),
		1,
		16);
	const auto cols = std::clamp(
		int(FieldInteger(L, index, "cols").value_or(grid.cols)),
		1,
		16);
	grid.rows = rows;
	grid.cols = cols;
	lua_getfield(L, index, "cells");
	if (lua_istable(L, -1)) {
		auto &cells = grid.cells;
		cells.clear();
		for (auto i = 1; i <= rows * cols; ++i) {
			lua_rawgeti(L, -1, i);
			cells.push_back(lua_isstring(L, -1) ? ToString(L, -1) : QString());
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, index, "marked");
	if (lua_istable(L, -1)) {
		auto &marked = grid.marked;
		marked.clear();
		const auto count = int(lua_rawlen(L, -1));
		for (auto i = 1; i <= count; ++i) {
			lua_rawgeti(L, -1, i);
			if (lua_isinteger(L, -1)) {
				marked.insert(int(lua_tointeger(L, -1)) - 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, index, "checkered");
	if (!lua_isnil(L, -1)) {
		grid.checkered = lua_toboolean(L, -1);
	}
	lua_pop(L, 1);
	if (grid.widget) {
		grid.widget->update(
			grid.rows,
			grid.cols,
			grid.cells,
			grid.marked,
			grid.checkered);
	}
}

int Plugin::grid(lua_State *L) {
	luaL_checktype(L, 1, LUA_TTABLE);
	const auto window = Core::App().activePrimaryWindow();
	if (!window) {
		lua_pushnil(L);
		return 1;
	}
	const auto id = ++_nextId;
	auto &grid = _grids[id];
	grid.title = std::make_shared<rpl::variable<QString>>(name());
	grid.status = std::make_shared<rpl::variable<QString>>();
	lua_getfield(L, 1, "on_click");
	grid.clickRef = lua_isfunction(L, -1)
		? luaL_ref(L, LUA_REGISTRYINDEX)
		: (lua_pop(L, 1), LUA_NOREF);
	lua_getfield(L, 1, "on_close");
	grid.closeRef = lua_isfunction(L, -1)
		? luaL_ref(L, LUA_REGISTRYINDEX)
		: (lua_pop(L, 1), LUA_NOREF);

	auto labels = QStringList();
	lua_getfield(L, 1, "buttons");
	if (lua_istable(L, -1)) {
		const auto count = int(lua_rawlen(L, -1));
		for (auto i = 1; i <= count; ++i) {
			lua_rawgeti(L, -1, i);
			if (lua_istable(L, -1)) {
				labels.push_back(FieldString(L, -1, "label"));
				lua_getfield(L, -1, "on_click");
				grid.buttonRefs.push_back(lua_isfunction(L, -1)
					? luaL_ref(L, LUA_REGISTRYINDEX)
					: (lua_pop(L, 1), LUA_NOREF));
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);

	const auto weak = base::make_weak(this);
	const auto title = grid.title;
	const auto status = grid.status;
	auto box = Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(title->value());
		box->setWidth(st::boxWideWidth);
		const auto widget = box->addRow(object_ptr<GridWidget>(
			box,
			[=](int row, int col) {
				const auto plugin = weak.get();
				if (!plugin) {
					return;
				}
				const auto i = plugin->_grids.find(id);
				if (i == end(plugin->_grids)
					|| i->second.clickRef == LUA_NOREF) {
					return;
				}
				plugin->pushRef(i->second.clickRef);
				lua_pushinteger(plugin->_lua, row);
				lua_pushinteger(plugin->_lua, col);
				plugin->call(2, 0);
			}));
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			status->value(),
			st::boxLabel));
		if (const auto plugin = weak.get()) {
			const auto i = plugin->_grids.find(id);
			if (i != end(plugin->_grids)) {
				auto &grid = i->second;
				grid.box = box.get();
				grid.widget = widget;
				widget->update(
					grid.rows,
					grid.cols,
					grid.cells,
					grid.marked,
					grid.checkered);
			}
		}
		for (auto index = 0; index != int(labels.size()); ++index) {
			box->addButton(rpl::single(labels[index]), [=] {
				const auto plugin = weak.get();
				if (!plugin) {
					return;
				}
				const auto i = plugin->_grids.find(id);
				if (i == end(plugin->_grids)
					|| index >= int(i->second.buttonRefs.size())
					|| i->second.buttonRefs[index] == LUA_NOREF) {
					return;
				}
				plugin->pushRef(i->second.buttonRefs[index]);
				plugin->call(0, 0);
			});
		}
		box->addButton(rpl::single(Tr("Close", "Закрыть")), [=] {
			box->closeBox();
		});
		box->boxClosing() | rpl::on_next([=] {
			if (const auto plugin = weak.get()) {
				plugin->closeGrid(id, true);
			}
		}, box->lifetime());
	});
	applyGridSpec(grid, 1);
	window->uiShow()->showBox(std::move(box));
	lua_pushinteger(L, id);
	return 1;
}

int Plugin::gridUpdate(lua_State *L) {
	const auto id = int(luaL_checkinteger(L, 1));
	luaL_checktype(L, 2, LUA_TTABLE);
	const auto i = _grids.find(id);
	if (i != end(_grids)) {
		applyGridSpec(i->second, 2);
	}
	return 0;
}

int Plugin::gridClose(lua_State *L) {
	closeGrid(int(luaL_checkinteger(L, 1)), false);
	return 0;
}

void Plugin::closeGrid(int id, bool notify) {
	const auto i = _grids.find(id);
	if (i == end(_grids)) {
		return;
	}
	auto grid = std::move(i->second);
	_grids.erase(i);
	if (!notify && grid.box) {
		grid.box->closeBox();
	}
	if (notify && grid.closeRef != LUA_NOREF) {
		pushRef(grid.closeRef);
		call(0, 0);
	}
	unref(grid.clickRef);
	unref(grid.closeRef);
	for (auto &ref : grid.buttonRefs) {
		unref(ref);
	}
}

void Plugin::dispatchMessage(const MessageData &data) {
	const auto i = _handlers.find(u"message"_q);
	if (i == end(_handlers)) {
		return;
	}
	for (const auto ref : std::vector<int>(i->second)) {
		pushRef(ref);
		PushMessage(_lua, data);
		call(1, 0);
	}
}

std::optional<QString> Plugin::dispatchSend(
		const ChatData &chat,
		const QString &text,
		bool *cancel) {
	const auto i = _handlers.find(u"send"_q);
	if (i == end(_handlers)) {
		return std::nullopt;
	}
	auto result = std::optional<QString>();
	for (const auto ref : std::vector<int>(i->second)) {
		pushRef(ref);
		lua_createtable(_lua, 0, 5);
		SetField(_lua, "account", int64(chat.account));
		SetField(_lua, "chat", chat.chat);
		SetField(_lua, "chat_name", chat.name);
		SetField(_lua, "chat_type", chat.type);
		SetField(_lua, "text", result.value_or(text));
		if (!call(1, 1)) {
			continue;
		}
		if (lua_isboolean(_lua, -1) && !lua_toboolean(_lua, -1)) {
			*cancel = true;
		} else if (lua_isstring(_lua, -1)) {
			result = ToString(_lua, -1);
		}
		lua_pop(_lua, 1);
		if (*cancel) {
			break;
		}
	}
	return result;
}

bool Plugin::hasCommand(const QString &name) const {
	return _commands.contains(name);
}

bool Plugin::runCommand(
		const QString &name,
		const QString &args,
		const ChatData &chat) {
	const auto i = _commands.find(name);
	if (i == end(_commands)) {
		return false;
	}
	pushRef(i->second.ref);
	PushString(_lua, args);
	PushChat(_lua, chat);
	call(2, 0);
	return true;
}

bool Plugin::hides(const QString &text) const {
	for (const auto &prefix : _hidePrefixes) {
		if (text.startsWith(prefix)) {
			return true;
		}
	}
	return false;
}

void Plugin::fillChatMenu(
		const ChatData &chat,
		const Ui::Menu::MenuCallback &addAction) {
	for (const auto &item : _chatMenu) {
		const auto ref = item.ref;
		const auto weak = base::make_weak(this);
		addAction(item.label, [=] {
			if (const auto plugin = weak.get()) {
				const auto session = SessionById(chat.account);
				const auto current = CurrentSession(session);
				plugin->pushRef(ref);
				PushChat(plugin->_lua, chat);
				plugin->call(1, 0);
			}
		}, &st::menuIconCustomize);
	}
}

void Plugin::fillMessageMenu(
		not_null<Ui::PopupMenu*> menu,
		const MessageData &data) {
	for (const auto &item : _messageMenu) {
		const auto ref = item.ref;
		const auto weak = base::make_weak(this);
		menu->addAction(item.label, [=] {
			if (const auto plugin = weak.get()) {
				const auto session = SessionById(data.account);
				const auto current = CurrentSession(session);
				plugin->pushRef(ref);
				PushMessage(plugin->_lua, data);
				plugin->call(1, 0);
			}
		}, &st::menuIconCustomize);
	}
}

void DispatchMessage(
		not_null<Main::Session*> session,
		const MessageData &data) {
	const auto current = CurrentSession(session);
	auto ids = QStringList();
	for (const auto &plugin : Instance().running) {
		ids.push_back(plugin->id());
	}
	for (const auto &id : ids) {
		if (const auto plugin = Running(id)) {
			plugin->dispatchMessage(data);
		}
	}
}

} // namespace

void StartSession(not_null<Main::Session*> session) {
	auto &state = Loaded();
	state.sessions.emplace(session);
	session->lifetime().add([=] {
		auto &state = Instance();
		state.sessions.remove(session);
		if (state.current == session) {
			state.current = nullptr;
		}
	});
	StartEnabled();

	session->data().newItemAdded(
	) | rpl::filter([](not_null<HistoryItem*> item) {
		return !Instance().running.empty()
			&& IsServerMsgId(item->id)
			&& !item->isService();
	}) | rpl::on_next([=](not_null<HistoryItem*> item) {
		const auto data = Message(item);
		crl::on_main(session, [=] {
			DispatchMessage(session, data);
		});
	}, session->lifetime());
}

QString Folder() {
	const auto result = cWorkingDir() + u"plugins/"_q;
	QDir().mkpath(result);
	return result;
}

std::vector<PluginInfo> List() {
	const auto &state = Loaded();
	auto result = std::vector<PluginInfo>();
	const auto files = QDir(Folder()).entryInfoList(
		{ u"*.lua"_q },
		QDir::Files,
		QDir::Name | QDir::IgnoreCase);
	for (const auto &file : files) {
		auto info = ReadInfo(file);
		info.enabled = state.enabled.contains(info.id);
		if (const auto plugin = Running(info.id)) {
			info.running = true;
			info.settings = plugin->settings();
			info.error = plugin->error();
		} else if (const auto i = state.errors.find(info.id)
			; i != end(state.errors)) {
			info.error = i->second;
		}
		result.push_back(std::move(info));
	}
	return result;
}

std::optional<PluginInfo> Lookup(const QString &id) {
	for (auto &info : List()) {
		if (info.id == id) {
			return std::move(info);
		}
	}
	return std::nullopt;
}

void SetEnabled(const QString &id, bool enabled) {
	auto &state = Loaded();
	if (enabled) {
		state.enabled.emplace(id);
		Start(id);
	} else {
		state.enabled.remove(id);
		state.errors.remove(id);
		Stop(id);
	}
	Save();
	state.updates.fire({});
}

void Reload(const QString &id) {
	auto &state = Loaded();
	if (state.enabled.contains(id)) {
		Start(id);
		state.updates.fire({});
	}
}

int EnabledCount() {
	auto result = 0;
	const auto &state = Loaded();
	const auto folder = QDir(Folder());
	for (const auto &id : state.enabled) {
		if (folder.exists(id + u".lua"_q)) {
			++result;
		}
	}
	return result;
}

rpl::producer<> Updates() {
	return Instance().updates.events();
}

QVariant Value(const QString &id, const QString &key) {
	const auto &state = Loaded();
	const auto values = state.values.value(id).toObject();
	return values.contains(key) ? values.value(key).toVariant() : QVariant();
}

void SetValue(const QString &id, const QString &key, const QVariant &value) {
	auto &state = Loaded();
	auto values = state.values.value(id).toObject();
	if (value.isValid()) {
		values.insert(key, QJsonValue::fromVariant(value));
	} else {
		values.remove(key);
	}
	state.values.insert(id, values);
	Save();
}

bool HandleOutgoing(Api::MessageToSend &message) {
	auto &state = Instance();
	if (state.running.empty() || state.sendingFromPlugin) {
		return false;
	}
	const auto history = message.action.history;
	const auto session = &history->session();
	const auto current = CurrentSession(session);
	const auto chat = Chat(history->peer);
	const auto text = message.textWithTags.text;
	static const auto command = QRegularExpression(
		u"^\\.([A-Za-z0-9_]+)(?:\\s+(.*))?$"_q,
		QRegularExpression::DotMatchesEverythingOption);
	if (const auto match = command.match(text.trimmed()); match.hasMatch()) {
		const auto name = match.captured(1).toLower();
		for (const auto &plugin : state.running) {
			if (plugin->hasCommand(name)) {
				const auto id = plugin->id();
				const auto args = match.captured(2).trimmed();
				crl::on_main(session, [=] {
					const auto current = CurrentSession(session);
					if (const auto plugin = Running(id)) {
						plugin->runCommand(name, args, chat);
					}
				});
				return true;
			}
		}
	}
	auto ids = QStringList();
	for (const auto &plugin : state.running) {
		ids.push_back(plugin->id());
	}
	auto cancel = false;
	auto replaced = std::optional<QString>();
	for (const auto &id : ids) {
		if (const auto plugin = Running(id)) {
			const auto now = replaced.value_or(text);
			if (auto result = plugin->dispatchSend(chat, now, &cancel)) {
				replaced = std::move(result);
			}
			if (cancel) {
				return true;
			}
		}
	}
	if (replaced && *replaced != text) {
		if (replaced->isEmpty()) {
			return true;
		}
		message.textWithTags = { *replaced };
	}
	return false;
}

bool IsHidden(not_null<const HistoryItem*> item) {
	const auto &state = Instance();
	if (state.running.empty()) {
		return false;
	}
	const auto &text = item->originalText().text;
	if (text.isEmpty()) {
		return false;
	}
	for (const auto &plugin : state.running) {
		if (plugin->hides(text)) {
			return true;
		}
	}
	return false;
}

void FillChatMenu(
		not_null<PeerData*> peer,
		not_null<Window::SessionController*> controller,
		const Ui::Menu::MenuCallback &addAction) {
	const auto &state = Instance();
	if (state.running.empty()) {
		return;
	}
	const auto chat = Chat(peer);
	for (const auto &plugin : state.running) {
		plugin->fillChatMenu(chat, addAction);
	}
}

void FillMessageMenu(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item) {
	const auto &state = Instance();
	if (state.running.empty()
		|| !IsServerMsgId(item->id)
		|| item->isService()) {
		return;
	}
	const auto data = Message(item);
	for (const auto &plugin : state.running) {
		plugin->fillMessageMenu(menu, data);
	}
}

} // namespace Zengram::Plugins
