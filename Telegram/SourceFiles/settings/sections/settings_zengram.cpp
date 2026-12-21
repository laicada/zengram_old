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
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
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

void BuildGhostSection(SectionBuilder &builder) {
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle({
		.id = u"zengram/ghost"_q,
		.title = rpl::single(Tr("Ghost mode", "Режим «призрак»")),
		.keywords = { u"ghost"_q, u"privacy"_q },
	});
	AddToggle(
		builder,
		"ghost_read",
		Option::GhostRead,
		Tr("Don't send read receipts", "Не отправлять «прочитано»"),
		{ u"ghost"_q, u"read"_q });
	AddToggle(
		builder,
		"ghost_online",
		Option::GhostOnline,
		Tr("Always appear offline", "Всегда «не в сети»"),
		{ u"ghost"_q, u"online"_q, u"offline"_q });
	AddToggle(
		builder,
		"ghost_typing",
		Option::GhostTyping,
		Tr("Don't send \"typing...\"", "Не показывать «печатает…»"),
		{ u"ghost"_q, u"typing"_q });
	AddToggle(
		builder,
		"ghost_stories",
		Option::GhostStories,
		Tr("View stories anonymously", "Смотреть истории незаметно"),
		{ u"ghost"_q, u"stories"_q });
	builder.addSkip();
	builder.addDividerText(rpl::single(Tr(
		"Chats you open still look read here, but senders keep seeing "
		"them as unread. Other Telegram apps on your account are not "
		"affected.",
		"Открытые чаты у вас выглядят прочитанными, но собеседник "
		"по-прежнему видит сообщения непрочитанными. На другие "
		"приложения Telegram с вашим аккаунтом это не влияет.")));
}

void BuildHistorySection(SectionBuilder &builder) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"zengram/history"_q,
		.title = rpl::single(Tr("Message history", "История сообщений")),
		.keywords = { u"deleted"_q, u"edited"_q },
	});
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
	builder.addSkip();
	builder.addDividerText(rpl::single(Tr(
		"Messages that others delete stay in the chat with the "
		"\"deleted\" mark. Previous versions of edited messages are in "
		"the message menu. Both work for messages loaded while Zengram is "
		"running, and are kept until you quit it.",
		"Сообщения, которые удалил собеседник, остаются в чате с пометкой "
		"«удалено». Прошлые версии изменённых сообщений — в меню "
		"сообщения, пункт «История правок». Работает для сообщений, "
		"загруженных, пока Zengram открыт, и хранится до выхода из него.")));
}

void BuildMessagesSection(SectionBuilder &builder) {
	const auto controller = builder.controller();

	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"zengram/messages"_q,
		.title = rpl::single(Tr(
			"Sending and notifications",
			"Отправка и уведомления")),
		.keywords = { u"undo"_q, u"quiet"_q },
	});
	AddToggle(
		builder,
		"undo_send",
		Option::UndoSend,
		Tr("Undo send (5 seconds)", "Отмена отправки (5 секунд)"),
		{ u"undo"_q, u"send"_q });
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
	AddToggle(
		builder,
		"send_uncompressed",
		Option::SendUncompressed,
		Tr("Send images without compression", "Отправлять фото без сжатия"),
		{ u"compress"_q, u"file"_q, u"photo"_q });
	builder.addSkip();
	builder.addDividerText(rpl::single(Tr(
		"\"Send silently by default\", \"Mute until I reply\" and "
		"\"Screenshot of an area\" are in a chat's menu. "
		"Add a chat to quiet hours from its menu. \"Remind me\", "
		"\"Alert when online\" and \"Hide messages from…\" are in the "
		"message and chat menus.",
		"«Отправлять без звука по умолчанию», «Без звука, пока я не "
		"отвечу» и «Скриншот области» — в меню чата. "
		"Чат добавляется в тихие часы через его меню. «Напомнить», "
		"«Уведомить, когда в сети» и «Скрыть сообщения от…» — в меню "
		"сообщений и чатов.")));
}

void BuildChatsSection(SectionBuilder &builder) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"zengram/chats"_q,
		.title = rpl::single(Tr("Chats and interface", "Чаты и интерфейс")),
		.keywords = { u"pin"_q, u"forward"_q, u"copy"_q, u"id"_q },
	});
	AddToggle(
		builder,
		"local_pins",
		Option::LocalPins,
		Tr("Local pins without limit", "Локальные закрепы без лимита"),
		{ u"pin"_q, u"limit"_q });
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
	AddToggle(
		builder,
		"show_ids",
		Option::ShowIds,
		Tr("Show message and user IDs", "Показывать ID сообщений и пользователей"),
		{ u"id"_q, u"peer"_q });
	AddToggle(
		builder,
		"hide_stories_bar",
		Option::HideStoriesBar,
		Tr("Hide stories bar", "Скрыть панель историй"),
		{ u"stories"_q });
	AddToggle(
		builder,
		"hide_call_buttons",
		Option::HideCallButtons,
		Tr("Hide call buttons", "Скрыть кнопки звонка"),
		{ u"call"_q });
	builder.addSkip();
	builder.addDividerText(rpl::single(Tr(
		"Local pins live only on this computer and sit below the "
		"regular pinned chats: use \"Pin locally\" in a chat's menu. "
		"IDs appear in the message menu and in profiles.",
		"Локальные закрепы хранятся только на этом компьютере и стоят "
		"под обычными закреплёнными чатами: пункт «Закрепить локально» "
		"в меню чата. ID видны в меню сообщения и в профиле.")));
}

void BuildToolsSection(SectionBuilder &builder) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"zengram/tools"_q,
		.title = rpl::single(Tr(
			"Search, translation, voice",
			"Поиск, перевод, голосовые")),
		.keywords = { u"search"_q, u"translate"_q, u"voice"_q },
	});
	AddToggle(
		builder,
		"search_filters",
		Option::SearchFilters,
		Tr("Filters in global search", "Фильтры в поиске по всем чатам"),
		{ u"search"_q, u"filter"_q, u"date"_q });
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
	builder.addSkip();
	builder.addDividerText(rpl::single(Tr(
		"Search filters (type, date, sender) are in the menu on the right "
		"of the \"Messages\" bar in search results; \"From a person\" "
		"looks through private chats and small groups. Translation is in "
		"the right-click menu of the message field and uses Telegram's "
		"translator, the same as \"Translate\" on messages. Voice "
		"messages are recognized offline by a speech model that is "
		"downloaded once per language: Settings > Calls > Transcription.",
		"Фильтры поиска (тип, дата, от кого) — в меню справа на полоске "
		"«Сообщения» в результатах поиска; «От человека» ищет в личных "
		"чатах и небольших группах. Перевод — в меню правой кнопки в поле "
		"ввода, через переводчик Telegram, как «Перевести» у сообщений. "
		"Голосовые распознаются офлайн моделью речи, которая один раз "
		"скачивается для каждого языка: Настройки > Звонки > Расшифровка.")));
}

void BuildOtherSection(SectionBuilder &builder) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"zengram/other"_q,
		.title = rpl::single(Tr("Other", "Разное")),
		.keywords = { u"ads"_q, u"window"_q },
	});
	AddToggle(
		builder,
		"hide_ads",
		Option::HideAds,
		Tr("Hide sponsored messages", "Скрывать рекламу в каналах"),
		{ u"ads"_q, u"sponsored"_q });
	AddToggle(
		builder,
		"window_on_top",
		Option::WindowOnTop,
		Tr("Keep window on top", "Окно поверх всех окон"),
		{ u"window"_q, u"top"_q });
	builder.addSkip();

	// Time spent today: a quiet line at the very bottom.
	builder.addDividerText(::Zengram::UsageTodayValue(
	) | rpl::map([](int seconds) {
		return Tr("Today in Zengram: ", "Сегодня в Zengram: ")
			+ ::Zengram::FormatUsage(seconds);
	}));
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

void BuildLookSection(SectionBuilder &builder) {
	const auto controller = builder.controller();
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"zengram/look"_q,
		.title = rpl::single(Tr("Appearance", "Оформление")),
		.keywords = { u"theme"_q, u"color"_q },
	});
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
	builder.addSkip();
	builder.addDividerText(rpl::single(Tr(
		"Colors, bubbles, background and ZEN effects, live. "
		"Export the theme to a file to share it.",
		"Цвета, пузыри, фон и эффекты ZEN с живым просмотром. "
		"Тему можно сохранить в файл и поделиться.")));
}

void BuildZengramSectionContent(SectionBuilder &builder) {
	BuildLookSection(builder);
	BuildGhostSection(builder);
	BuildHistorySection(builder);
	BuildMessagesSection(builder);
	BuildChatsSection(builder);
	BuildToolsSection(builder);
	BuildOtherSection(builder);
	BuildUpdatesSection(builder);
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
