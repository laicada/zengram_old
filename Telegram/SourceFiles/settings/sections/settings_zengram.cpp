/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/sections/settings_zengram.h"

#include "core/version.h"
#include "lang/lang_keys.h"
#include "settings/sections/settings_main.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "settings/settings_common_session.h"
#include "boxes/connection_box.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_cleanup.h"
#include "zengram/zengram_hidden_chats.h"
#include "zengram/zengram_temporary_join.h"
#include "zengram/zengram_read_delay.h"
#include "zengram/zengram_settings.h"
#include "zengram/zengram_updater.h"
#include "zengram/zengram_theme_editor.h"

#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Settings {
namespace {

using namespace Builder;
using ::Zengram::Option;
using ::Zengram::Tr;

void TimeSpanBox(
		not_null<Ui::GenericBox*> box,
		QString title,
		QString about,
		int fromNow,
		int toNow,
		Fn<void(int from, int to)> save) {
	box->setTitle(rpl::single(title));
	const auto from = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Tr("From (HH:MM)", "С (ЧЧ:ММ)")),
		::Zengram::FormatMinutes(fromNow)));
	const auto to = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Tr("To (HH:MM)", "До (ЧЧ:ММ)")),
		::Zengram::FormatMinutes(toNow)));
	Ui::AddDividerText(box->verticalLayout(), rpl::single(about));
	box->setFocusCallback([=] {
		from->setFocusFast();
	});
	box->addButton(tr::lng_settings_save(), [=] {
		const auto fromValue = ::Zengram::ParseMinutes(from->getLastText());
		const auto toValue = ::Zengram::ParseMinutes(to->getLastText());
		if (!fromValue) {
			from->showError();
		} else if (!toValue) {
			to->showError();
		} else {
			save(*fromValue, *toValue);
			box->closeBox();
		}
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

void QuietHoursBox(not_null<Ui::GenericBox*> box) {
	TimeSpanBox(
		box,
		Tr("Quiet hours", "Тихие часы"),
		Tr(
			"Chats are added to quiet hours from their menu.",
			"Чаты добавляются в тихие часы через их меню (⋮)."),
		::Zengram::QuietFrom(),
		::Zengram::QuietTo(),
		::Zengram::SetQuietHours);
}

void HumanReadNightBox(not_null<Ui::GenericBox*> box) {
	const auto night = ::Zengram::HumanReadNight();
	TimeSpanBox(
		box,
		Tr("Night", "Ночь"),
		Tr(
			"Chats wait for the morning. Set the same time twice to turn it off.",
			"Чаты ждут до утра. Чтобы выключить, поставьте одинаковое время."),
		night.from,
		night.till,
		[](int from, int to) { ::Zengram::SetHumanReadNight({ from, to }); });
}

void KeywordsBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(rpl::single(Tr("Keywords", "Ключевые слова")));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Tr("Words, comma separated", "Слова через запятую")),
		::Zengram::KeywordsText()));
	Ui::AddDividerText(box->verticalLayout(), rpl::single(Tr(
		"Highlighted and notify you even in muted chats.",
		"Подсветка и уведомления даже из чатов без звука.")));
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	box->addButton(tr::lng_settings_save(), [=] {
		::Zengram::SetKeywordsText(field->getLastText());
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

Ui::SettingsButton *AddToggle(
		SectionBuilder &builder,
		const char *id,
		Option option,
		QString title,
		QStringList keywords) {
	const auto toggle = builder.addButton({
		.id = u"zengram/"_q + QString::fromLatin1(id),
		.title = rpl::single(title),
		.st = &st::settingsButtonNoIcon,
		.toggled = ::Zengram::EnabledValue(option),
		.keywords = std::move(keywords),
	});
	if (toggle) {
		toggle->toggledChanges(
		) | rpl::filter([=](bool enabled) {
			return (enabled != ::Zengram::Enabled(option));
		}) | rpl::on_next([=](bool enabled) {
			::Zengram::SetEnabled(option, enabled);
		}, toggle->lifetime());
	}
	return toggle;
}

void AddCheck(
		SectionBuilder &builder,
		const char *id,
		Option option,
		QString title,
		QStringList keywords) {
	const auto check = builder.addCheckbox({
		.id = u"zengram/"_q + QString::fromLatin1(id),
		.title = rpl::single(title),
		.checked = ::Zengram::Enabled(option),
		.keywords = std::move(keywords),
	});
	if (check) {
		check->checkedChanges(
		) | rpl::filter([=](bool enabled) {
			return (enabled != ::Zengram::Enabled(option));
		}) | rpl::on_next([=](bool enabled) {
			::Zengram::SetEnabled(option, enabled);
		}, check->lifetime());
		::Zengram::EnabledValue(
			option
		) | rpl::filter([=](bool enabled) {
			return (enabled != check->checked());
		}) | rpl::on_next([=](bool enabled) {
			check->setChecked(enabled);
		}, check->lifetime());
	}
}

void AddDivider(
		SectionBuilder &builder,
		const char *english,
		const char *russian) {
	builder.addSkip();
	builder.addDividerText(rpl::single(Tr(english, russian)));
}

void AddTitle(
		SectionBuilder &builder,
		const char *id,
		QString title,
		QStringList keywords,
		bool first = false) {
	if (first) {
		builder.addSkip(st::settingsPrivacySkip);
	} else {
		builder.addSkip();
	}
	builder.addSubsectionTitle({
		.id = u"zengram/"_q + QString::fromLatin1(id),
		.title = rpl::single(title),
		.keywords = std::move(keywords),
	});
}

// --- Privacy ---

void BuildGhost(SectionBuilder &builder) {
	AddTitle(
		builder,
		"ghost",
		Tr("Ghost mode", "Режим призрака"),
		{ u"ghost"_q, u"privacy"_q },
		true);
	const auto master = builder.addButton({
		.id = u"zengram/ghost_all"_q,
		.title = ::Zengram::GhostCountValue(
		) | rpl::map([](int count) {
			return Tr("Ghost mode", "Режим призрака")
				+ u"  %1/5"_q.arg(count);
		}),
		.st = &st::settingsButtonNoIcon,
		.toggled = ::Zengram::GhostActiveValue(),
		.keywords = { u"ghost"_q, u"offline"_q, u"read"_q },
	});
	if (master) {
		master->toggledChanges(
		) | rpl::filter([=](bool active) {
			return (active != ::Zengram::GhostActive());
		}) | rpl::on_next([=](bool active) {
			::Zengram::SetGhostActive(active);
		}, master->lifetime());
	}
	AddCheck(
		builder,
		"ghost_read",
		Option::GhostRead,
		Tr("Don't read messages", "Не читать сообщения"),
		{ u"ghost"_q, u"read"_q });
	AddCheck(
		builder,
		"ghost_stories",
		Option::GhostStories,
		Tr("Don't read stories", "Не читать истории"),
		{ u"ghost"_q, u"stories"_q });
	AddCheck(
		builder,
		"ghost_online",
		Option::GhostOnline,
		Tr("Don't send \"online\"", "Не отправлять «онлайн»"),
		{ u"ghost"_q, u"online"_q, u"offline"_q });
	AddCheck(
		builder,
		"ghost_typing",
		Option::GhostTyping,
		Tr("Don't send \"typing\"", "Не отправлять «печатает»"),
		{ u"ghost"_q, u"typing"_q });
	AddCheck(
		builder,
		"ghost_auto_offline",
		Option::GhostAutoOffline,
		Tr("Automatic \"offline\"", "Автоматический «офлайн»"),
		{ u"ghost"_q, u"offline"_q });
	builder.addSkip();
	AddDivider(
		builder,
		"Only you see the chats you open as read.",
		"Чаты выглядят прочитанными только у вас.");

	AddToggle(
		builder,
		"ghost_read_on_action",
		Option::GhostReadOnAction,
		Tr("Read on actions", "Читать при действиях"),
		{ u"ghost"_q, u"read"_q, u"reaction"_q });
	AddDivider(
		builder,
		"Your message or reaction marks the chat as read.",
		"Ваше сообщение или реакция отмечает чат прочитанным.");
	AddToggle(
		builder,
		"ghost_schedule",
		Option::GhostSchedule,
		Tr("Send through the schedule", "Использовать отложку"),
		{ u"ghost"_q, u"schedule"_q, u"delay"_q });
	AddDivider(
		builder,
		"Messages are sent in 12 seconds (30 with files). Hides \"online\".",
		"Сообщения уходят через 12 секунд (с файлами 30). Скрывает «в сети».");
	AddToggle(
		builder,
		"ghost_stories_ask",
		Option::GhostStoriesAsk,
		Tr("Offer ghost mode for stories", "Предлагать призрака для историй"),
		{ u"ghost"_q, u"stories"_q });
	AddDivider(
		builder,
		"Asks before you open a story.",
		"Спрашивает перед открытием истории.");
}

void BuildStreamer(SectionBuilder &builder) {
	AddTitle(
		builder,
		"streamer",
		Tr("Streamer mode", "Режим стримера"),
		{ u"streamer"_q, u"stream"_q });
	AddToggle(
		builder,
		"streamer_mode",
		Option::StreamerMode,
		Tr("Streamer mode", "Режим стримера"),
		{ u"streamer"_q, u"stream"_q, u"phone"_q });
	AddDivider(
		builder,
		"Hides message text, phone numbers and balances from the screen.",
		"Прячет с экрана тексты сообщений, номера и балансы.");
}

void BuildMetadata(SectionBuilder &builder) {
	AddTitle(
		builder,
		"metadata",
		Tr("Metadata", "Метаданные"),
		{ u"metadata"_q, u"exif"_q, u"gps"_q });
	AddToggle(
		builder,
		"strip_metadata",
		Option::StripMetadata,
		Tr("Clean metadata of photos", "Чистить метаданные фото"),
		{ u"metadata"_q, u"exif"_q, u"gps"_q, u"location"_q });
	AddDivider(
		builder,
		"Removes location, camera and date from JPEG and PNG.",
		"Убирает место, камеру и дату из JPEG и PNG.");
}

void BuildSpy(SectionBuilder &builder) {
	AddTitle(
		builder,
		"history",
		Tr("Spy mode", "Режим шпиона"),
		{ u"deleted"_q, u"edited"_q });
	AddToggle(
		builder,
		"keep_deleted",
		Option::KeepDeleted,
		Tr("Keep deleted messages", "Сохранять удалённые сообщения"),
		{ u"deleted"_q, u"messages"_q });
	AddToggle(
		builder,
		"keep_edits",
		Option::KeepEdits,
		Tr("Keep edit history", "Сохранять историю правок"),
		{ u"edited"_q, u"history"_q });
	AddDivider(
		builder,
		"Edit history is in the message menu. Kept until you quit Zengram.",
		"История правок в меню сообщения. Хранится до выхода из Zengram.");
}

void BuildPrivacyCategory(SectionBuilder &builder) {
	BuildGhost(builder);
	BuildStreamer(builder);
	BuildMetadata(builder);
	BuildSpy(builder);
}

// --- Messages ---

void BuildMessagesCategory(SectionBuilder &builder) {
	AddTitle(
		builder,
		"sending",
		Tr("Sending", "Отправка"),
		{ u"undo"_q, u"send"_q },
		true);
	AddToggle(
		builder,
		"undo_send",
		Option::UndoSend,
		Tr("Undo send (5 seconds)", "Отмена отправки (5 секунд)"),
		{ u"undo"_q, u"send"_q });
	AddToggle(
		builder,
		"forward_no_author",
		Option::ForwardNoAuthor,
		Tr("Forward without author by default", "Пересылать без автора по умолчанию"),
		{ u"forward"_q, u"author"_q, u"names"_q });
	AddToggle(
		builder,
		"copy_plain_text",
		Option::CopyPlainText,
		Tr("Copy messages without names and time", "Копировать сообщения без имён и времени"),
		{ u"copy"_q, u"text"_q });
	AddDivider(
		builder,
		"To cancel sending, right-click the message.",
		"Отменить отправку можно правой кнопкой по сообщению.");

	AddTitle(
		builder,
		"typing",
		Tr("Typing", "Набор текста"),
		{ u"layout"_q, u"keyboard"_q });
	AddToggle(
		builder,
		"fix_layout",
		Option::FixLayout,
		Tr("Fix a wrong keyboard layout", "Исправлять раскладку"),
		{ u"layout"_q, u"keyboard"_q, u"punto"_q });
	AddDivider(
		builder,
		"Press Pause or Ctrl+Shift+L and \"ghbdtn\" becomes \"привет\". Press again to go back. The keys can be changed in Settings > Chat Settings > Keyboard Shortcuts.",
		"Нажмите Pause или Ctrl+Shift+L, и «ghbdtn» станет «привет». Ещё раз вернёт как было. Клавиши меняются в Настройки > Настройки чатов > Горячие клавиши.");

	AddTitle(
		builder,
		"confirm",
		Tr("Ask before sending", "Защита от промахов"),
		{ u"confirm"_q, u"call"_q, u"sticker"_q, u"voice"_q });
	AddToggle(
		builder,
		"confirm_calls",
		Option::ConfirmCalls,
		Tr("Confirm calls", "Подтверждать звонки"),
		{ u"confirm"_q, u"call"_q });
	AddToggle(
		builder,
		"confirm_stickers",
		Option::ConfirmStickers,
		Tr("Confirm stickers", "Подтверждать стикеры"),
		{ u"confirm"_q, u"sticker"_q });
	AddToggle(
		builder,
		"confirm_voice",
		Option::ConfirmVoice,
		Tr("Confirm voice messages", "Подтверждать голосовые"),
		{ u"confirm"_q, u"voice"_q });
	AddDivider(
		builder,
		"A recorded voice message waits for you: listen, send or delete it.",
		"Записанное голосовое ждёт: его можно прослушать, отправить или удалить.");

	AddTitle(
		builder,
		"message_look",
		Tr("Links and time", "Ссылки и время"),
		{ u"link"_q, u"time"_q, u"seconds"_q });
	AddToggle(
		builder,
		"clean_links",
		Option::CleanLinks,
		Tr("Clean links", "Чистые ссылки"),
		{ u"link"_q, u"utm"_q, u"tracking"_q });
	AddToggle(
		builder,
		"show_seconds",
		Option::ShowSeconds,
		Tr("Seconds in message time", "Секунды во времени сообщений"),
		{ u"time"_q, u"seconds"_q });
	AddDivider(
		builder,
		"Removes utm_…, igsh and other trackers when you copy or send a link.",
		"Убирает utm_…, igsh и другую слежку при копировании и отправке.");

	AddTitle(
		builder,
		"tools",
		Tr("Translation and voice", "Перевод и голосовые"),
		{ u"translate"_q, u"voice"_q });
	AddToggle(
		builder,
		"translate_own",
		Option::TranslateOwn,
		Tr("Translate my text before sending", "Перевод своего текста перед отправкой"),
		{ u"translate"_q, u"language"_q });
	AddToggle(
		builder,
		"local_transcribe",
		Option::LocalTranscribe,
		Tr("Transcribe voice messages on this computer", "Расшифровка голосовых на компьютере"),
		{ u"voice"_q, u"transcribe"_q, u"speech"_q });
	AddDivider(
		builder,
		"Translation: right-click the message field. Speech model: Settings > Calls > Transcription.",
		"Перевод: правой кнопкой в поле ввода. Модель речи: Настройки > Звонки > Расшифровка.");
}

// --- Notifications ---

void BuildNotificationsCategory(SectionBuilder &builder) {
	const auto controller = builder.controller();

	AddTitle(
		builder,
		"quiet",
		Tr("Quiet hours", "Тихие часы"),
		{ u"quiet"_q, u"night"_q },
		true);
	AddToggle(
		builder,
		"quiet_hours",
		Option::QuietHours,
		Tr("Quiet hours for chosen chats", "Тихие часы для выбранных чатов"),
		{ u"quiet"_q, u"night"_q, u"mute"_q });
	builder.addButton({
		.id = u"zengram/quiet_hours_time"_q,
		.title = rpl::single(Tr("Quiet hours time", "Время тихих часов")),
		.st = &st::settingsButtonNoIcon,
		.label = ::Zengram::QuietHoursLabel(),
		.onClick = [=] {
			controller->show(Box(QuietHoursBox));
		},
		.keywords = { u"quiet"_q, u"night"_q },
	});
	AddDivider(
		builder,
		"Add chats from their menu.",
		"Чаты добавляются через их меню.");

	AddTitle(
		builder,
		"keywords_title",
		Tr("Keywords", "Ключевые слова"),
		{ u"keyword"_q });
	AddToggle(
		builder,
		"keyword_alerts",
		Option::KeywordAlerts,
		Tr("Keyword alerts", "Ключевые слова"),
		{ u"keyword"_q, u"highlight"_q, u"mention"_q });
	builder.addButton({
		.id = u"zengram/keywords"_q,
		.title = rpl::single(Tr("Keywords list", "Список слов")),
		.st = &st::settingsButtonNoIcon,
		.label = ::Zengram::KeywordsValue(
		) | rpl::map([](const QString &text) {
			return text.isEmpty() ? Tr("None", "Не задано") : text;
		}),
		.onClick = [=] {
			controller->show(Box(KeywordsBox));
		},
		.keywords = { u"keyword"_q },
	});
	AddDivider(
		builder,
		"Highlighted and notify you even in muted chats.",
		"Подсветка и уведомления даже из чатов без звука.");

	AddTitle(
		builder,
		"codes",
		Tr("Login codes", "Коды для входа"),
		{ u"code"_q });
	AddToggle(
		builder,
		"copy_code",
		Option::CopyCode,
		Tr("\"Copy code\" button", "Кнопка «Скопировать код»"),
		{ u"code"_q, u"copy"_q, u"login"_q });
	AddDivider(
		builder,
		"Appears in a notification when a message has a code. Not shown when message text is hidden in notifications.",
		"Появляется в уведомлении, когда в сообщении есть код. Если текст в уведомлениях скрыт, кнопки нет.");
}

// --- Chats and folders ---

void BuildChatsCategory(SectionBuilder &builder) {
	AddTitle(
		builder,
		"chats",
		Tr("Chat list", "Список чатов"),
		{ u"pin"_q, u"id"_q },
		true);
	AddToggle(
		builder,
		"local_pins",
		Option::LocalPins,
		Tr("Local pins without limit", "Локальные закрепы без лимита"),
		{ u"pin"_q, u"limit"_q });
	AddToggle(
		builder,
		"show_ids",
		Option::ShowIds,
		Tr("Show message and user IDs", "Показывать ID сообщений и пользователей"),
		{ u"id"_q, u"peer"_q });
	AddToggle(
		builder,
		"search_filters",
		Option::SearchFilters,
		Tr("Filters in global search", "Фильтры в поиске по всем чатам"),
		{ u"search"_q, u"filter"_q, u"date"_q });
	AddToggle(
		builder,
		"to_beginning",
		Option::ToBeginning,
		Tr("\"To the beginning\" in the chat menu", "«К началу чата» в меню чата"),
		{ u"beginning"_q, u"first"_q, u"jump"_q });
	AddToggle(
		builder,
		"show_registration",
		Option::ShowRegistration,
		Tr("Registration date in profiles", "Дата регистрации в профиле"),
		{ u"registration"_q, u"date"_q, u"age"_q });
	AddDivider(
		builder,
		"To pin locally, use the chat menu. Search filters are above the found messages. The registration date is approximate.",
		"Закрепить локально можно в меню чата. Фильтры видны над найденными сообщениями. Дата регистрации примерная.");

	AddTitle(
		builder,
		"in_chats",
		Tr("Inside chats", "Внутри чатов"),
		{ u"service"_q, u"time"_q });
	AddToggle(
		builder,
		"hide_service_noise",
		Option::HideServiceNoise,
		Tr("Hide service messages in groups", "Скрывать служебные сообщения в группах"),
		{ u"service"_q, u"joined"_q, u"left"_q, u"pinned"_q });
	AddToggle(
		builder,
		"peer_time",
		Option::PeerTime,
		Tr("Local time of the other person", "Время собеседника"),
		{ u"time"_q, u"city"_q, u"zone"_q });
	AddDivider(
		builder,
		"Hides who joined, left or pinned a message. To see a person's time near the name, set the city in the chat menu.",
		"Скрывает, кто вошёл, вышел или закрепил сообщение. Чтобы видеть время у имени, укажите город в меню чата (⋮).");

	const auto controller = builder.controller();
	AddTitle(
		builder,
		"hidden_chats_title",
		Tr("Hidden chats", "Скрытые чаты"),
		{ u"hide"_q, u"hidden"_q });
	builder.addButton({
		.id = u"zengram/hidden_chats"_q,
		.title = rpl::single(Tr("Hidden chats", "Скрытые чаты")),
		.st = &st::settingsButtonNoIcon,
		.label = (controller
			? ::Zengram::HiddenChatsCountValue(
				&controller->session()
			) | rpl::map([](int count) {
				return count ? QString::number(count) : Tr("None", "Нет");
			})
			: rpl::producer<QString>()),
		.onClick = [=] {
			::Zengram::ShowHiddenChatsBox(controller);
		},
		.keywords = { u"hide"_q, u"hidden"_q },
	});
	AddDivider(
		builder,
		"Hide a chat with a right click. Private chats return with a new message, groups with a mention or a reply to you.",
		"Скрыть чат: правой кнопкой по нему. Личный вернётся с новым сообщением, группа с упоминанием или ответом вам.");

	AddTitle(
		builder,
		"cleanup_title",
		Tr("Cleanup", "Уборка"),
		{ u"cleanup"_q, u"delete"_q });
	builder.addButton({
		.id = u"zengram/cleanup"_q,
		.title = rpl::single(Tr("Clean up chats", "Убрать лишнее")),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			::Zengram::ShowCleanupBox(controller);
		},
		.keywords = {
			u"cleanup"_q,
			u"delete"_q,
			u"leave"_q,
			u"dead"_q,
			u"unread"_q,
			u"space"_q,
		},
	});
	AddDivider(
		builder,
		"Chats that went silent, channels you don't read and downloaded files. You choose what to delete.",
		"Затихшие чаты, каналы, которые вы не читаете, и скачанные файлы. Что удалить, выбираете вы.");

	AddTitle(
		builder,
		"temporary_joins_title",
		Tr("Temporary joins", "Временные вступления"),
		{ u"leave"_q, u"temporary"_q });
	builder.addButton({
		.id = u"zengram/temporary_joins"_q,
		.title = rpl::single(Tr("Temporary joins", "Временные вступления")),
		.st = &st::settingsButtonNoIcon,
		.label = (controller
			? ::Zengram::TemporaryJoinsCountValue(
				&controller->session()
			) | rpl::map([](int count) {
				return count ? QString::number(count) : Tr("None", "Нет");
			})
			: rpl::producer<QString>()),
		.onClick = [=] {
			::Zengram::ShowTemporaryJoinsBox(controller);
		},
		.keywords = { u"leave"_q, u"join"_q, u"temporary"_q },
	});
	AddDivider(
		builder,
		"Zengram leaves a group or a channel by itself. The time is set in its menu. If Zengram is closed then, it leaves at the next start.",
		"Zengram сам выходит из группы или канала. Срок ставится в меню чата. Если Zengram в это время закрыт, он выйдет при следующем запуске.");
}

// --- Channels and media ---

void BuildMediaCategory(SectionBuilder &builder) {
	AddTitle(
		builder,
		"media",
		Tr("Channels and media", "Каналы и медиа"),
		{ u"ads"_q, u"media"_q },
		true);
	AddToggle(
		builder,
		"hide_ads",
		Option::HideAds,
		Tr("Hide sponsored messages", "Скрывать рекламу в каналах"),
		{ u"ads"_q, u"sponsored"_q });
	AddToggle(
		builder,
		"hide_stories_bar",
		Option::HideStoriesBar,
		Tr("Hide stories bar", "Скрыть панель историй"),
		{ u"stories"_q });
	AddToggle(
		builder,
		"send_uncompressed",
		Option::SendUncompressed,
		Tr("Send images without compression", "Отправлять фото без сжатия"),
		{ u"compress"_q, u"file"_q, u"photo"_q });
	AddToggle(
		builder,
		"exact_counts",
		Option::ExactCounts,
		Tr("Exact numbers of views", "Точные числа просмотров"),
		{ u"views"_q, u"subscribers"_q, u"count"_q });
	AddToggle(
		builder,
		"clear_file_names",
		Option::ClearFileNames,
		Tr("Chat and date in file names", "Чат и дата в именах файлов"),
		{ u"file"_q, u"name"_q, u"save"_q });
	AddDivider(
		builder,
		"Numbers: 12,483 instead of 12.4K. \"Screenshot of an area\" is in a chat's menu.",
		"Числа: 12 483 вместо 12,4K. «Скриншот области» в меню чата.");
}

// --- Appearance ---

void BuildAppearanceCategory(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddTitle(
		builder,
		"look",
		Tr("Theme", "Оформление"),
		{ u"theme"_q, u"color"_q },
		true);
	builder.addButton({
		.id = u"zengram/theme_editor"_q,
		.title = rpl::single(Tr("Theme editor", "Редактор темы")),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			::Zengram::ShowThemeEditor(&controller->window());
		},
		.keywords = {
			u"theme"_q,
			u"color"_q,
			u"bubble"_q,
			u"glow"_q,
			u"zen"_q,
		},
	});
	AddDivider(
		builder,
		"Colors, bubbles, background and ZEN effects.",
		"Цвета, сообщения, фон и эффекты ZEN.");

	AddTitle(
		builder,
		"appearance",
		Tr("Window and interface", "Окно и интерфейс"),
		{ u"window"_q, u"interface"_q });
	AddToggle(
		builder,
		"window_on_top",
		Option::WindowOnTop,
		Tr("Keep window on top", "Окно поверх всех окон"),
		{ u"window"_q, u"top"_q });
	AddToggle(
		builder,
		"hide_call_buttons",
		Option::HideCallButtons,
		Tr("Hide call buttons", "Скрыть кнопки звонка"),
		{ u"call"_q });
	builder.addSkip();
}

void BuildUpdatesSection(SectionBuilder &builder) {
	using namespace ::Zengram::Updater;
	const auto controller = builder.controller();
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"zengram/updates"_q,
		.title = rpl::single(Tr("Updates", "Обновления")),
		.keywords = { u"update"_q, u"version"_q },
	});
	AddToggle(
		builder,
		"auto_update",
		Option::AutoUpdate,
		Tr("Check for updates automatically", "Проверять обновления"),
		{ u"update"_q, u"auto"_q });
	builder.addButton({
		.id = u"zengram/check_update"_q,
		.title = Value() | rpl::map([](const Status &status) {
			return HasUpdate(status)
				? ButtonText(status)
				: Tr("Check for updates", "Проверить обновления");
		}),
		.st = &st::settingsButtonNoIcon,
		.label = Value() | rpl::map([](const Status &status) {
			switch (status.state) {
			case State::Checking:
				return Tr("Checking...", "Проверка...");
			case State::Latest:
				return Tr("Latest version", "Последняя версия");
			case State::Available:
				return status.version;
			case State::Failed:
				return status.error;
			}
			return QString();
		}),
		.onClick = [=] {
			if (HasUpdate(Current())) {
				ShowUpdateBox(controller->uiShow());
			} else {
				Check();
			}
		},
		.keywords = { u"update"_q, u"version"_q },
	});
	builder.addSkip();
	builder.addDividerText(rpl::single(Tr(
		"Zengram %1, based on Telegram Desktop %2.",
		"Zengram %1, основан на Telegram Desktop %2.").arg(
			CurrentVersion(),
			QString::fromLatin1(AppVersionStr))));
}

// --- Accounts and data ---

void BuildAccountsCategory(SectionBuilder &builder) {
	AddTitle(
		builder,
		"accounts",
		Tr("Accounts and data", "Аккаунты и данные"),
		{ u"accounts"_q, u"usage"_q },
		true);
	builder.addButton({
		.id = u"zengram/usage_today"_q,
		.title = rpl::single(Tr("Today in Zengram", "Сегодня в Zengram")),
		.st = &st::settingsButtonNoIcon,
		.label = ::Zengram::UsageTodayValue(
		) | rpl::map(::Zengram::FormatUsage),
		.keywords = { u"usage"_q, u"time"_q },
	});
	AddDivider(
		builder,
		"Up to 32 accounts.",
		"До 32 аккаунтов.");
	BuildUpdatesSection(builder);
}

// --- Network ---

void BuildNetworkCategory(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddTitle(
		builder,
		"network",
		Tr("Network", "Сеть"),
		{ u"proxy"_q, u"network"_q },
		true);
	builder.addButton({
		.id = u"zengram/proxy"_q,
		.title = rpl::single(Tr(
			"Proxy and bypassing blocks",
			"Прокси и обход блокировок")),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			controller->show(ProxiesBoxController::CreateOwningBox(
				&controller->session().account()));
		},
		.keywords = { u"proxy"_q, u"websocket"_q, u"bypass"_q },
	});
	AddDivider(
		builder,
		"If Telegram is blocked, turn on WebSocket there.",
		"Если Telegram заблокирован, включите там WebSocket.");
}

// --- Experimental ---

[[nodiscard]] QString ExperimentalTitle() {
	return ::Zengram::Enabled(Option::Experimental)
		? Tr("Experimental", "Экспериментальное")
		: u"ᚴᛞᚩᚹᛉ ᚣᚤᛔᛂᚦᚷ ᛅᚣᛜᛀ"_q;
}

// The section is there, but nobody can tell what is inside. The runes mean
// nothing, and rows have no ids to keep them out of the settings search.
void BuildClosedExperimental(SectionBuilder &builder) {
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle(rpl::single(u"ᚥᚻᚺᚤᚯ"_q));
	const auto toggle = builder.addButton({
		.title = rpl::single(u"ᚥᛃᚻᚣᛔᛄ ᚮᛈᛈᛅᛞᚣ ᛄᛅᚹᚣ"_q),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(false),
	});
	if (toggle) {
		toggle->setToggleLocked(true);
		toggle->setAttribute(Qt::WA_TransparentForMouseEvents);
		toggle->setFocusPolicy(Qt::NoFocus);
	}
	builder.addSkip();
	builder.addDividerText(rpl::single(
		u"ᚲᚺᚩᛂᚧᛄᚳ ᛃᛔᛋ ᚫᚦᛅᛄᛈᚬ ᚷᚦᛃᛍᚤᛄᚣᛇ ᚭᚿᛋᛂᚻ ᛑᚴᚽᛅ ᛝᚽᚷᚳᚯᛒᚫ ᛌᛑᚯᚥᛄᚳ ᛁᚿᛘ ᚵᛎᚼᚲᛆᚤᚧᛀ ᚺᚪᛐᚵᚩ"_q));
}

void BuildExperimentalCategory(SectionBuilder &builder) {
	if (!::Zengram::Enabled(Option::Experimental)) {
		BuildClosedExperimental(builder);
		return;
	}
	AddTitle(
		builder,
		"runes_title",
		Tr("Runes", "Руны"),
		{ u"runes"_q, u"cipher"_q, u"encrypt"_q, u"secret"_q },
		true);
	AddToggle(
		builder,
		"runes",
		Option::Runes,
		Tr("Send messages in runes", "Отправлять сообщения рунами"),
		{ u"runes"_q, u"cipher"_q, u"encrypt"_q, u"lock"_q });
	AddDivider(
		builder,
		"Adds a lock by the message field. With the lock closed, others see runes and Zengram shows the text. Right-click the lock to set a secret word. When this is off there is no lock, but runes from others are still readable.",
		"Добавляет замочек у поля ввода. Замок закрыт: в других приложениях видны руны, в Zengram текст. Секретное слово: правой кнопкой по замку. Если выключить, замочка не будет, но чужие руны всё равно читаются.");

	const auto controller = builder.controller();
	AddTitle(
		builder,
		"human_read_title",
		Tr("Human delay", "Человеческая задержка"),
		{ u"ghost"_q, u"read"_q, u"delay"_q });
	const auto humanRead = AddToggle(
		builder,
		"human_read",
		Option::HumanRead,
		Tr("Mark as read later", "Отмечать прочитанным не сразу"),
		{ u"ghost"_q, u"read"_q, u"delay"_q, u"human"_q });
	if (humanRead) {
		// The delay is a part of ghost mode and does nothing without it.
		humanRead->toggledChanges(
		) | rpl::filter(rpl::mappers::_1) | rpl::on_next([=] {
			::Zengram::SetEnabled(Option::GhostRead, true);
		}, humanRead->lifetime());
	}
	builder.addButton({
		.id = u"zengram/human_read_pace"_q,
		.title = rpl::single(Tr("Pace", "Темп")),
		.st = &st::settingsButtonNoIcon,
		.label = ::Zengram::HumanReadPaceValue(
		) | rpl::map(::Zengram::ReadPaceName),
		.onClick = [=] {
			controller->show(Box(::Zengram::DefaultPaceBox));
		},
		.keywords = { u"read"_q, u"delay"_q },
	});
	builder.addButton({
		.id = u"zengram/human_read_night"_q,
		.title = rpl::single(Tr("Night", "Ночь")),
		.st = &st::settingsButtonNoIcon,
		.label = ::Zengram::HumanReadNightLabel(),
		.onClick = [=] {
			controller->show(Box(HumanReadNightBox));
		},
		.keywords = { u"read"_q, u"night"_q },
	});
	AddToggle(
		builder,
		"human_read_online",
		Option::HumanReadOnline,
		Tr("Appear online for a moment", "Появляться в сети на пару секунд"),
		{ u"ghost"_q, u"online"_q });
	AddDivider(
		builder,
		"Works together with \"Don't read messages\". Others see your chats as read after a random time, and not at night. If you answer, a few seconds before the answer. The pace for one person is in the menu of the chat.",
		"Работает вместе с «Не читать сообщения». Галочки появляются через случайное время, но не ночью. Если вы отвечаете, то за пару секунд до ответа. Темп для одного человека: в меню чата.");
	AddTitle(
		builder,
		"voice_parts_title",
		Tr("Voice messages", "Голосовые"),
		{ u"voice"_q, u"part"_q, u"timecode"_q });
	AddToggle(
		builder,
		"voice_parts",
		Option::VoiceParts,
		Tr("Reply to a part of a voice message", "Ответ на кусок голосового"),
		{ u"voice"_q, u"part"_q, u"reply"_q, u"timecode"_q });
	AddDivider(
		builder,
		"Right-click a voice message to choose the seconds.",
		"Правой кнопкой по голосовому: выберите нужные секунды.");
}

// --- Sections ---

#define ZENGRAM_SECTION(Name, Method, Icon, Title) \
class Name : public Section<Name> { \
public: \
	Name( \
		QWidget *parent, \
		not_null<Window::SessionController*> controller) \
	: Section(parent, controller) { \
		setupContent(); \
	} \
	[[nodiscard]] rpl::producer<QString> title() override { \
		return rpl::single(Title); \
	} \
private: \
	void setupContent(); \
}; \
const auto k##Name##Meta = BuildHelper({ \
	.id = Name::Id(), \
	.parentId = ZengramSettings::Id(), \
	.title = &tr::lng_settings_section_zengram, \
	.icon = &st::Icon, \
	.customTitle = [] { return Title; }, \
}, [](SectionBuilder &builder) { \
	Method(builder); \
}); \
void Name::setupContent() { \
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this); \
	build(content, k##Name##Meta.build); \
	Ui::ResizeFitChild(this, content); \
}

#define ZENGRAM_CATEGORY(Name, Method, Icon, En, Ru) \
	ZENGRAM_SECTION(Name, Method, Icon, Tr(En, Ru))

class ZengramSettings : public Section<ZengramSettings> {
public:
	ZengramSettings(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;

private:
	void setupContent();

};

ZENGRAM_CATEGORY(
	PrivacyCategory,
	BuildPrivacyCategory,
	menuIconLock,
	"Privacy",
	"Приватность")
ZENGRAM_CATEGORY(
	MessagesCategory,
	BuildMessagesCategory,
	menuIconChatBubble,
	"Messages",
	"Сообщения")
ZENGRAM_CATEGORY(
	NotificationsCategory,
	BuildNotificationsCategory,
	menuIconNotifications,
	"Notifications",
	"Уведомления")
ZENGRAM_CATEGORY(
	ChatsCategory,
	BuildChatsCategory,
	menuIconChats,
	"Chats and folders",
	"Чаты и папки")
ZENGRAM_CATEGORY(
	MediaCategory,
	BuildMediaCategory,
	menuIconChannel,
	"Channels and media",
	"Каналы и медиа")
ZENGRAM_CATEGORY(
	AppearanceCategory,
	BuildAppearanceCategory,
	menuIconPalette,
	"Appearance",
	"Внешний вид")
ZENGRAM_CATEGORY(
	AccountsCategory,
	BuildAccountsCategory,
	menuIconStorage,
	"Accounts and data",
	"Аккаунты и данные")
ZENGRAM_CATEGORY(
	NetworkCategory,
	BuildNetworkCategory,
	menuIconNetwork,
	"Network",
	"Сеть")
ZENGRAM_SECTION(
	ExperimentalCategory,
	BuildExperimentalCategory,
	menuIconExperimental,
	ExperimentalTitle())

#undef ZENGRAM_CATEGORY
#undef ZENGRAM_SECTION

void BuildZengramSectionContent(SectionBuilder &builder) {
	builder.addSkip(st::settingsPrivacySkip);
	const auto add = [&](Type id, const char *en, const char *ru, auto &icon) {
		builder.addSectionButton({
			.title = rpl::single(Tr(en, ru)),
			.targetSection = id,
			.icon = { &icon },
		});
	};
	add(PrivacyCategory::Id(), "Privacy", "Приватность", st::menuIconLock);
	add(
		MessagesCategory::Id(),
		"Messages",
		"Сообщения",
		st::menuIconChatBubble);
	add(
		NotificationsCategory::Id(),
		"Notifications",
		"Уведомления",
		st::menuIconNotifications);
	add(
		ChatsCategory::Id(),
		"Chats and folders",
		"Чаты и папки",
		st::menuIconChats);
	add(
		MediaCategory::Id(),
		"Channels and media",
		"Каналы и медиа",
		st::menuIconChannel);
	add(
		AppearanceCategory::Id(),
		"Appearance",
		"Внешний вид",
		st::menuIconPalette);
	add(
		AccountsCategory::Id(),
		"Accounts and data",
		"Аккаунты и данные",
		st::menuIconStorage);
	add(NetworkCategory::Id(), "Network", "Сеть", st::menuIconNetwork);
	builder.addSectionButton({
		.title = rpl::single(ExperimentalTitle()),
		.targetSection = ExperimentalCategory::Id(),
		.icon = { &st::menuIconExperimental },
	});
	builder.addSkip();
	builder.addDividerText(rpl::single(Tr(
		"Zengram settings are common to all accounts.",
		"Настройки Zengram общие для всех аккаунтов.")));
}

const auto kMeta = BuildHelper({
	.id = ZengramSettings::Id(),
	.parentId = MainId(),
	.title = &tr::lng_settings_section_zengram,
	.icon = &st::menuIconCustomize,
}, [](SectionBuilder &builder) {
	BuildZengramSectionContent(builder);
});

const SectionBuildMethod kZengramSection = kMeta.build;

ZengramSettings::ZengramSettings(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

rpl::producer<QString> ZengramSettings::title() {
	return tr::lng_settings_section_zengram();
}

void ZengramSettings::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kZengramSection);
	Ui::ResizeFitChild(this, content);
}

} // namespace

Type ZengramId() {
	return ZengramSettings::Id();
}

} // namespace Settings
