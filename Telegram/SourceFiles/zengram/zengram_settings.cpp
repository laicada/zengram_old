/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_settings.h"

#include "zengram/zengram_updater.h"
#include "zengram/zengram_names.h"

#include "base/random.h"
#include "base/timer.h"
#include "core/application.h"
#include "data/data_session.h"
#include "lang/lang_instance.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "settings.h"
#include "window/main_window.h"
#include "window/window_controller.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtGui/QGuiApplication>
#include <QtGui/QWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#endif // Q_OS_WIN

namespace Zengram {
namespace {

struct OptionInfo {
	Option option;
	const char *key;
	bool byDefault;
};

constexpr auto kOptions = std::array{
	OptionInfo{ Option::GhostRead, "ghost_read", false },
	OptionInfo{ Option::GhostOnline, "ghost_online", false },
	OptionInfo{ Option::GhostTyping, "ghost_typing", false },
	OptionInfo{ Option::GhostStories, "ghost_stories", false },
	OptionInfo{ Option::KeepDeleted, "keep_deleted", false },
	OptionInfo{ Option::KeepEdits, "keep_edits", false },
	OptionInfo{ Option::HideAds, "hide_ads", false },
	OptionInfo{ Option::WindowOnTop, "window_on_top", false },
	OptionInfo{ Option::UndoSend, "undo_send", false },
	OptionInfo{ Option::QuietHours, "quiet_hours", false },
	OptionInfo{ Option::ForwardNoAuthor, "forward_no_author", false },
	OptionInfo{ Option::CopyPlainText, "copy_plain_text", false },
	OptionInfo{ Option::ShowIds, "show_ids", false },
	OptionInfo{ Option::HideStoriesBar, "hide_stories_bar", false },
	OptionInfo{ Option::HideCallButtons, "hide_call_buttons", false },
	OptionInfo{ Option::LocalPins, "local_pins", false },
	OptionInfo{ Option::SendUncompressed, "send_uncompressed", false },
	OptionInfo{ Option::KeywordAlerts, "keyword_alerts", false },
	OptionInfo{ Option::SearchFilters, "search_filters", false },
	OptionInfo{ Option::TranslateOwn, "translate_own", false },
	OptionInfo{ Option::LocalTranscribe, "local_transcribe", false },
	OptionInfo{ Option::StreamerMode, "streamer_mode", false },
	OptionInfo{ Option::GhostAutoOffline, "ghost_auto_offline", false },
	OptionInfo{ Option::GhostReadOnAction, "ghost_read_on_action", false },
	OptionInfo{ Option::GhostSchedule, "ghost_schedule", false },
	OptionInfo{ Option::GhostStoriesAsk, "ghost_stories_ask", false },
	OptionInfo{ Option::StripMetadata, "strip_metadata", false },
	OptionInfo{ Option::ConfirmCalls, "confirm_calls", false },
	OptionInfo{ Option::ConfirmStickers, "confirm_stickers", false },
	OptionInfo{ Option::ConfirmVoice, "confirm_voice", false },
	OptionInfo{ Option::CleanLinks, "clean_links", false },
	OptionInfo{ Option::ToBeginning, "to_beginning", false },
	OptionInfo{ Option::ShowSeconds, "show_seconds", false },
	OptionInfo{ Option::ExactCounts, "exact_counts", false },
	OptionInfo{ Option::ClearFileNames, "clear_file_names", false },
	OptionInfo{ Option::ShowRegistration, "show_registration", false },
	OptionInfo{ Option::Runes, "runes", false },
	OptionInfo{ Option::HumanRead, "human_read", false },
	OptionInfo{ Option::HumanReadOnline, "human_read_online", true },
	OptionInfo{ Option::VoiceParts, "voice_parts", false },
	OptionInfo{ Option::Experimental, "experimental", true },
	OptionInfo{ Option::FixLayout, "fix_layout", false },
	OptionInfo{ Option::CopyCode, "copy_code", false },
	OptionInfo{ Option::HideServiceNoise, "hide_service_noise", false },
	OptionInfo{ Option::PeerTime, "peer_time", false },
	OptionInfo{ Option::AutoUpdate, "auto_update", true },
};

constexpr auto kGhostOptions = std::array{
	Option::GhostRead,
	Option::GhostOnline,
	Option::GhostTyping,
	Option::GhostStories,
	Option::GhostAutoOffline,
};

constexpr auto kDefaultQuietFrom = 23 * 60;
constexpr auto kDefaultQuietTo = 8 * 60;

constexpr auto kNamesSaltSize = 16;

constexpr auto kUsageTick = crl::time(60 * 1000);

struct State {
	bool loaded = false;
	base::flat_map<Option, std::unique_ptr<rpl::variable<bool>>> values;
	rpl::variable<int> quietFrom = kDefaultQuietFrom;
	rpl::variable<int> quietTo = kDefaultQuietTo;
	rpl::variable<int> nightFrom = kDefaultQuietFrom;
	rpl::variable<int> nightTill = kDefaultQuietTo;
	rpl::variable<ReadPace> humanReadPace = ReadPace::Normal;
	rpl::variable<QString> keywords;
	QStringList keywordsList;
	QString translateTo;
	QByteArray namesSalt;
};

void ParseKeywords(State &state) {
	state.keywordsList.clear();
	for (const auto &part : state.keywords.current().split(',')) {
		const auto word = part.trimmed();
		if (!word.isEmpty()) {
			state.keywordsList.push_back(word);
		}
	}
}

[[nodiscard]] State &Instance() {
	static auto result = State();
	return result;
}

[[nodiscard]] QString SettingsPath() {
	return cWorkingDir() + u"tdata/zengram.json"_q;
}

void Load(State &state) {
	state.loaded = true;
	auto object = QJsonObject();
	auto file = QFile(SettingsPath());
	if (file.open(QIODevice::ReadOnly)) {
		object = QJsonDocument::fromJson(file.readAll()).object();
	}
	for (const auto &info : kOptions) {
		const auto key = QString::fromLatin1(info.key);
		const auto value = object.contains(key)
			? object.value(key).toBool(info.byDefault)
			: info.byDefault;
		state.values.emplace(
			info.option,
			std::make_unique<rpl::variable<bool>>(value));
	}
	const auto minutes = [&](const char *key, int byDefault) {
		const auto value = object.value(QString::fromLatin1(key));
		const auto result = value.toInt(byDefault);
		return (result >= 0 && result < 24 * 60) ? result : byDefault;
	};
	state.quietFrom = minutes("quiet_from", kDefaultQuietFrom);
	state.quietTo = minutes("quiet_to", kDefaultQuietTo);
	state.nightFrom = minutes("human_read_night_from", kDefaultQuietFrom);
	state.nightTill = minutes("human_read_night_to", kDefaultQuietTo);
	const auto pace = ReadPaceFromKey(
		object.value(u"human_read_pace"_q).toString());
	if (pace && *pace != ReadPace::AtOnce && *pace != ReadPace::Never) {
		state.humanReadPace = *pace;
	}
	state.keywords = object.value(u"keywords"_q).toString();
	ParseKeywords(state);
	state.translateTo = object.value(u"translate_to"_q).toString();
	state.namesSalt = QByteArray::fromBase64(
		object.value(u"names_salt"_q).toString().toLatin1());
}

[[nodiscard]] State &Loaded() {
	auto &state = Instance();
	if (!state.loaded) {
		Load(state);
	}
	return state;
}

[[nodiscard]] rpl::variable<bool> &Value(Option option) {
	auto &state = Loaded();
	const auto i = state.values.find(option);
	Assert(i != end(state.values));
	return *i->second;
}

void Save() {
	auto object = QJsonObject();
	for (const auto &info : kOptions) {
		object.insert(
			QString::fromLatin1(info.key),
			Value(info.option).current());
	}
	object.insert(u"quiet_from"_q, Loaded().quietFrom.current());
	object.insert(u"quiet_to"_q, Loaded().quietTo.current());
	object.insert(
		u"human_read_night_from"_q,
		Loaded().nightFrom.current());
	object.insert(u"human_read_night_to"_q, Loaded().nightTill.current());
	object.insert(
		u"human_read_pace"_q,
		ReadPaceKey(Loaded().humanReadPace.current()));
	object.insert(u"keywords"_q, Loaded().keywords.current());
	object.insert(u"translate_to"_q, Loaded().translateTo);
	if (!Loaded().namesSalt.isEmpty()) {
		object.insert(
			u"names_salt"_q,
			QString::fromLatin1(Loaded().namesSalt.toBase64()));
	}
	QDir().mkpath(cWorkingDir() + u"tdata"_q);
	auto file = QSaveFile(SettingsPath());
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
		file.commit();
	}
}

[[nodiscard]] rpl::producer<QString> SpanLabel(
		rpl::producer<int> from,
		rpl::producer<int> to) {
	return rpl::combine(
		std::move(from),
		std::move(to)
	) | rpl::map([](int from, int to) {
		return FormatMinutes(from) + QString::fromUtf8(" – ") + FormatMinutes(to);
	});
}

struct Usage {
	QString day;
	rpl::variable<int> seconds = 0;
	std::unique_ptr<base::Timer> timer;
	rpl::lifetime lifetime;
};

[[nodiscard]] Usage &UsageInstance() {
	static auto result = Usage();
	return result;
}

[[nodiscard]] QString UsagePath() {
	return cWorkingDir() + u"tdata/zengram_usage.json"_q;
}

[[nodiscard]] QString Today() {
	return QDate::currentDate().toString(Qt::ISODate);
}

void LoadUsage(Usage &usage) {
	usage.day = Today();
	auto file = QFile(UsagePath());
	if (file.open(QIODevice::ReadOnly)) {
		const auto object = QJsonDocument::fromJson(file.readAll()).object();
		usage.seconds = object.value(usage.day).toInt();
	}
}

void SaveUsage(const Usage &usage) {
	auto object = QJsonObject();
	auto file = QFile(UsagePath());
	if (file.open(QIODevice::ReadOnly)) {
		object = QJsonDocument::fromJson(file.readAll()).object();
		file.close();
	}
	object.insert(usage.day, usage.seconds.current());

	// Keep the last 60 days.
	auto keys = object.keys();
	std::sort(keys.begin(), keys.end());
	while (keys.size() > 60) {
		object.remove(keys.front());
		keys.pop_front();
	}
	QDir().mkpath(cWorkingDir() + u"tdata"_q);
	auto save = QSaveFile(UsagePath());
	if (save.open(QIODevice::WriteOnly)) {
		save.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
		save.commit();
	}
}

[[nodiscard]] bool AppIsActive() {
	auto result = false;
	Core::App().enumerateWindows([&](not_null<Window::Controller*> window) {
		if (window->widget()->isActiveWindow()) {
			result = true;
		}
	});
	return result;
}

void UsageTick() {
	auto &usage = UsageInstance();
	const auto today = Today();
	if (usage.day != today) {
		usage.day = today;
		usage.seconds = 0;
	}
	if (AppIsActive()) {
		usage.seconds = usage.seconds.current() + int(kUsageTick / 1000);
		SaveUsage(usage);
	}
}

#ifdef Q_OS_WIN
// Windows like the media viewer would open behind the main one otherwise.
void SetNativeOnTop(QWindow *window, bool enabled) {
	const auto type = window ? window->type() : Qt::Widget;
	if (!window
		|| !window->handle()
		|| (type != Qt::Window && type != Qt::Dialog && type != Qt::Tool)
		|| (window->flags() & Qt::WindowStaysOnTopHint)) {
		return;
	}
	const auto hwnd = reinterpret_cast<HWND>(window->winId());
	const auto has = (GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST);
	if (bool(has) != enabled) {
		SetWindowPos(
			hwnd,
			enabled ? HWND_TOPMOST : HWND_NOTOPMOST,
			0,
			0,
			0,
			0,
			SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	}
}
#endif // Q_OS_WIN

void ApplyWindowOnTop(bool enabled) {
#ifdef Q_OS_WIN
	// Changing Qt window flags recreates the native window, which the
	// custom title bar code doesn't expect: set the z-order directly.
	const auto focused = QGuiApplication::focusWindow();
	for (const auto window : QGuiApplication::topLevelWindows()) {
		if (window != focused) {
			SetNativeOnTop(window, enabled);
		}
	}
	SetNativeOnTop(focused, enabled); // The last one gets above others.
#else // Q_OS_WIN
	Core::App().enumerateWindows([&](not_null<Window::Controller*> window) {
		const auto widget = window->widget();
		const auto has = (widget->windowFlags() & Qt::WindowStaysOnTopHint);
		if (bool(has) == enabled) {
			return;
		}
		const auto visible = widget->isVisible();
		widget->setWindowFlag(Qt::WindowStaysOnTopHint, enabled);
		if (visible) {
			widget->show();
		}
	});
#endif // Q_OS_WIN
}

} // namespace

void StartApp() {
	auto &usage = UsageInstance();
	if (usage.timer) {
		return;
	}
	LoadUsage(usage);
	usage.timer = std::make_unique<base::Timer>(UsageTick);
	usage.timer->callEach(kUsageTick);
	Updater::Start();

	EnabledValue(
		Option::WindowOnTop
	) | rpl::on_next(ApplyWindowOnTop, usage.lifetime);
#ifdef Q_OS_WIN
	QObject::connect(
		qGuiApp,
		&QGuiApplication::focusWindowChanged,
		qGuiApp,
		[](QWindow *window) {
			if (Enabled(Option::WindowOnTop)) {
				SetNativeOnTop(window, true);
			}
		});
#endif // Q_OS_WIN

	// Streamer mode changes names and what the chat list paints.
	EnabledValue(
		Option::StreamerMode
	) | rpl::skip(1) | rpl::on_next([] {
		RefreshShownNames();
		Core::App().enumerateWindows([](not_null<Window::Controller*> w) {
			const auto widget = w->widget();
			widget->update();
			for (const auto child : widget->findChildren<QWidget*>()) {
				child->update();
			}
		});
	}, usage.lifetime);

	// These change what is laid out in messages: create their views again.
	rpl::merge(
		EnabledValue(Option::ShowSeconds) | rpl::skip(1),
		EnabledValue(Option::ExactCounts) | rpl::skip(1),
		EnabledValue(Option::HideServiceNoise) | rpl::skip(1)
	) | rpl::on_next([] {
		for (const auto &[index, account] : Core::App().domain().accounts()) {
			if (const auto session = account->maybeSession()) {
				session->data().refreshAllItemViews();
			}
		}
	}, usage.lifetime);
}

rpl::producer<int> UsageTodayValue() {
	return UsageInstance().seconds.value();
}

QString FormatUsage(int seconds) {
	const auto minutes = seconds / 60;
	const auto hours = minutes / 60;
	return hours
		? Tr("%1 h %2 min", "%1 ч %2 мин").arg(hours).arg(minutes % 60)
		: Tr("%1 min", "%1 мин").arg(minutes);
}

bool Enabled(Option option) {
	return Value(option).current();
}

void SetEnabled(Option option, bool enabled) {
	auto &value = Value(option);
	if (value.current() != enabled) {
		value = enabled;
		Save();
	}
}

rpl::producer<bool> EnabledValue(Option option) {
	return Value(option).value();
}

const QByteArray &NamesSalt() {
	auto &state = Loaded();
	if (state.namesSalt.size() != kNamesSaltSize) {
		state.namesSalt = QByteArray(kNamesSaltSize, Qt::Uninitialized);
		base::RandomFill(state.namesSalt.data(), kNamesSaltSize);
		Save();
	}
	return state.namesSalt;
}

bool GhostActive() {
	return ranges::all_of(kGhostOptions, Enabled);
}

rpl::producer<int> GhostCountValue() {
	return rpl::combine(
		EnabledValue(Option::GhostRead),
		EnabledValue(Option::GhostOnline),
		EnabledValue(Option::GhostTyping),
		EnabledValue(Option::GhostStories),
		EnabledValue(Option::GhostAutoOffline)
	) | rpl::map([](bool a, bool b, bool c, bool d, bool e) {
		return int(a) + int(b) + int(c) + int(d) + int(e);
	}) | rpl::distinct_until_changed();
}

rpl::producer<bool> GhostActiveValue() {
	return GhostCountValue(
	) | rpl::map(
		rpl::mappers::_1 == int(kGhostOptions.size())
	) | rpl::distinct_until_changed();
}

void SetGhostActive(bool active) {
	if (GhostActive() == active) {
		return;
	}
	for (const auto option : kGhostOptions) {
		// Set the value directly to save the file only once.
		Value(option) = active;
	}
	Save();
}

int QuietFrom() {
	return Loaded().quietFrom.current();
}

int QuietTo() {
	return Loaded().quietTo.current();
}

void SetQuietHours(int from, int to) {
	auto &state = Loaded();
	state.quietFrom = from;
	state.quietTo = to;
	Save();
}

ReadPace HumanReadPace() {
	return Loaded().humanReadPace.current();
}

void SetHumanReadPace(ReadPace pace) {
	Loaded().humanReadPace = pace;
	Save();
}

rpl::producer<ReadPace> HumanReadPaceValue() {
	return Loaded().humanReadPace.value();
}

NightSpan HumanReadNight() {
	const auto &state = Loaded();
	return { state.nightFrom.current(), state.nightTill.current() };
}

void SetHumanReadNight(NightSpan night) {
	auto &state = Loaded();
	state.nightFrom = night.from;
	state.nightTill = night.till;
	Save();
}

rpl::producer<QString> HumanReadNightLabel() {
	auto &state = Loaded();
	return SpanLabel(state.nightFrom.value(), state.nightTill.value());
}

QString TranslateTo() {
	return Loaded().translateTo;
}

void SetTranslateTo(const QString &code) {
	Loaded().translateTo = code;
	Save();
}

QString KeywordsText() {
	return Loaded().keywords.current();
}

void SetKeywordsText(const QString &text) {
	auto &state = Loaded();
	state.keywords = text.trimmed();
	ParseKeywords(state);
	Save();
}

rpl::producer<QString> KeywordsValue() {
	return Loaded().keywords.value();
}

std::optional<KeywordMatch> FindKeyword(const QString &text) {
	if (text.isEmpty() || !Enabled(Option::KeywordAlerts)) {
		return std::nullopt;
	}
	auto result = std::optional<KeywordMatch>();
	for (const auto &word : Loaded().keywordsList) {
		const auto index = text.indexOf(word, 0, Qt::CaseInsensitive);
		if (index >= 0 && (!result || index < result->from)) {
			result = KeywordMatch{ int(index), int(index + word.size()) };
		}
	}
	return result;
}

rpl::producer<QString> QuietHoursLabel() {
	auto &state = Loaded();
	return SpanLabel(state.quietFrom.value(), state.quietTo.value());
}

bool QuietNow() {
	if (!Enabled(Option::QuietHours)) {
		return false;
	}
	const auto time = QTime::currentTime();
	const auto now = time.hour() * 60 + time.minute();
	const auto from = QuietFrom();
	const auto to = QuietTo();
	return (from <= to)
		? (now >= from && now < to)
		: (now >= from || now < to);
}

QString FormatMinutes(int minutes) {
	return u"%1:%2"_q
		.arg(minutes / 60, 2, 10, QChar('0'))
		.arg(minutes % 60, 2, 10, QChar('0'));
}

std::optional<int> ParseMinutes(const QString &text) {
	const auto parts = text.trimmed().split(':');
	if (parts.size() != 2) {
		return std::nullopt;
	}
	auto okHours = false;
	auto okMinutes = false;
	const auto hours = parts[0].trimmed().toInt(&okHours);
	const auto minutes = parts[1].trimmed().toInt(&okMinutes);
	if (!okHours
		|| !okMinutes
		|| hours < 0
		|| hours > 23
		|| minutes < 0
		|| minutes > 59) {
		return std::nullopt;
	}
	return hours * 60 + minutes;
}

QString Tr(const char *english, const char *russian) {
	const auto id = Lang::GetInstance().id();
	return QString::fromUtf8(id.startsWith(u"ru"_q) ? russian : english);
}

} // namespace Zengram
