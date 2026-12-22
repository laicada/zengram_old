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

void QuietHoursBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(rpl::single(Tr("Quiet hours", "Тихие часы")));
	const auto from = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Tr("From (HH:MM)", "С (ЧЧ:ММ)")),
		::Zengram::FormatMinutes(::Zengram::QuietFrom())));
	const auto to = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Tr("To (HH:MM)", "До (ЧЧ:ММ)")),
		::Zengram::FormatMinutes(::Zengram::QuietTo())));
	Ui::AddDividerText(box->verticalLayout(), rpl::single(Tr(
		"Chats are added to quiet hours from their menu.",
		"Чаты добавляются в тихие часы через их меню (⋮).")));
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
			::Zengram::SetQuietHours(*fromValue, *toValue);
			box->closeBox();
		}
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

void KeywordsBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(rpl::single(Tr("Keywords", "Ключевые слова")));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Tr("Words, comma separated", "Слова через запятую")),
		::Zengram::KeywordsText()));
	Ui::AddDividerText(box->verticalLayout(), rpl::single(Tr(
		"Messages with these words are highlighted and notify you "
		"even in muted chats. Case does not matter.",
		"Сообщения с этими словами подсвечиваются и приходят "
		"уведомлением даже из чатов без звука. Регистр не важен.")));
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

void AddToggle(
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
		"The switch turns all of them on or off and remembers your choice. "
		"It is also in the main menu. Chats you open still look read "
		"here, but senders see them unread. \"Automatic offline\" sets "
		"you offline again right after you send something.",
		"Переключатель включает и выключает их все и запоминает ваш "
		"выбор, он есть и в боковом меню. Открытые чаты у вас выглядят "
		"прочитанными, но собеседник видит их непрочитанными. "
		"«Автоматический офлайн» сразу возвращает «не в сети» после "
		"отправки.");

	AddToggle(
		builder,
		"ghost_read_on_action",
		Option::GhostReadOnAction,
		Tr("Read on actions", "Читать при действиях"),
		{ u"ghost"_q, u"read"_q, u"reaction"_q });
	AddDivider(
		builder,
		"Reads the chat when you send a message or a reaction in it.",
		"Чат отмечается прочитанным, когда вы отправляете в него "
		"сообщение или реакцию.");
	AddToggle(
		builder,
		"ghost_schedule",
		Option::GhostSchedule,
		Tr("Send through the schedule", "Использовать отложку"),
		{ u"ghost"_q, u"schedule"_q, u"delay"_q });
	AddDivider(
		builder,
		"Messages are scheduled about 12 seconds ahead (30 with files), "
		"so that sending doesn't show you online. Not recommended on a "
		"slow connection.",
		"Сообщения ставятся в отложенные примерно на 12 секунд (с "
		"файлами — на 30), поэтому при отправке вы не появляетесь в "
		"сети. Не рекомендуется на слабом интернете.");
	AddToggle(
		builder,
		"ghost_stories_ask",
		Option::GhostStoriesAsk,
		Tr("Offer ghost mode for stories", "Предлагать призрака для историй"),
		{ u"ghost"_q, u"stories"_q });
	AddDivider(
		builder,
		"Asks before a story opens, offering to view stories anonymously.",
		"Перед открытием истории спрашивает, не включить ли незаметный "
		"просмотр.");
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
		"Hides message text in the chat list and in notifications, "
		"phone numbers and your balances, so that nothing private gets "
		"on screen while you stream. Also in the main menu.",
		"Скрывает текст сообщений в списке чатов и в уведомлениях, "
		"номера телефонов и ваши балансы, чтобы на стриме не попало "
		"ничего личного. Переключатель есть и в боковом меню.");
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
		"Removes EXIF (location, camera, date), XMP and comments from "
		"JPEG and PNG images you send, also when sent as files. The "
		"picture itself is not changed.",
		"Убирает EXIF (место съёмки, камеру, дату), XMP и комментарии из "
		"отправляемых JPEG и PNG, в том числе файлом. Само изображение "
		"не меняется.");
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
		"Messages that others delete stay in the chat with the "
		"\"deleted\" mark. Previous versions of edited messages are in "
		"the message menu. Both work for messages loaded while Zengram is "
		"running, and are kept until you quit it. \"Hide messages "
		"from…\" is in the message menu.",
		"Сообщения, которые удалил собеседник, остаются в чате с пометкой "
		"«удалено». Прошлые версии изменённых сообщений — в меню "
		"сообщения, пункт «История правок». Работает для сообщений, "
		"загруженных, пока Zengram открыт, и хранится до выхода из него. "
		"«Скрыть сообщения от…» — в меню сообщения.");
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
		"A message held by undo send can be cancelled from its right-click "
		"menu, one or all at once. \"Send silently by default\" and "
		"\"Remind me\" are in the chat and message menus.",
		"Сообщение, которое держит отмена отправки, можно отменить из "
		"меню правой кнопки — по одному или все сразу. «Отправлять без "
		"звука по умолчанию» и «Напомнить» — в меню чата и сообщения.");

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
		"Translation is in the right-click menu of the message field and "
		"uses Telegram's translator. Voice messages are recognized "
		"offline by a speech model that is downloaded once per language: "
		"Settings > Calls > Transcription.",
		"Перевод — в меню правой кнопки в поле ввода, через переводчик "
		"Telegram. Голосовые распознаются офлайн моделью речи, которая "
		"один раз скачивается для каждого языка: Настройки > Звонки > "
		"Расшифровка.");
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
		"Add a chat to quiet hours from its menu.",
		"Чат добавляется в тихие часы через его меню.");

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
		"Messages with these words are highlighted and notify you even in "
		"muted chats. \"Alert when online\" and \"Mute until I reply\" "
		"are in the chat menu.",
		"Сообщения с этими словами подсвечиваются и приходят уведомлением "
		"даже из заглушённых чатов. «Уведомить, когда в сети» и «Без "
		"звука, пока я не отвечу» — в меню чата.");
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
	AddDivider(
		builder,
		"Local pins live only on this computer and sit below the regular "
		"pinned chats: \"Pin locally\" in a chat's menu. IDs appear in the "
		"message menu and in profiles. Search filters (type, date, "
		"sender) are on the \"Messages\" bar of search results.",
		"Локальные закрепы хранятся только на этом компьютере и стоят под "
		"обычными закреплёнными: «Закрепить локально» в меню чата. ID "
		"видны в меню сообщения и в профиле. Фильтры поиска (тип, дата, "
		"от кого) — на полоске «Сообщения» в результатах поиска.");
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
	AddDivider(
		builder,
		"\"Screenshot of an area\" is in a chat's menu.",
		"«Скриншот области» — в меню чата.");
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
		"Colors, bubbles, background and ZEN effects, live. "
		"Export the theme to a file to share it.",
		"Цвета, пузыри, фон и эффекты ZEN с живым просмотром. "
		"Тему можно сохранить в файл и поделиться.");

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
		"Zengram allows up to 32 accounts: add them from the main menu. "
		"Zengram settings are common to all accounts.",
		"В Zengram можно добавить до 32 аккаунтов — через боковое меню. "
		"Настройки Zengram общие для всех аккаунтов.");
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
		"Connection through WebSocket when Telegram is blocked is turned "
		"on in the proxy settings.",
		"Подключение через WebSocket, когда Telegram заблокирован, "
		"включается в настройках прокси.");
}

// --- Sections ---

#define ZENGRAM_CATEGORY(Name, Method, Icon, En, Ru) \
class Name : public Section<Name> { \
public: \
	Name( \
		QWidget *parent, \
		not_null<Window::SessionController*> controller) \
	: Section(parent, controller) { \
		setupContent(); \
	} \
	[[nodiscard]] rpl::producer<QString> title() override { \
		return rpl::single(Tr(En, Ru)); \
	} \
private: \
	void setupContent(); \
}; \
const auto k##Name##Meta = BuildHelper({ \
	.id = Name::Id(), \
	.parentId = ZengramSettings::Id(), \
	.title = &tr::lng_settings_section_zengram, \
	.icon = &st::Icon, \
	.customTitle = [] { return Tr(En, Ru); }, \
}, [](SectionBuilder &builder) { \
	Method(builder); \
}); \
void Name::setupContent() { \
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this); \
	build(content, k##Name##Meta.build); \
	Ui::ResizeFitChild(this, content); \
}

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

#undef ZENGRAM_CATEGORY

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
