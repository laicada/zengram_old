/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_theme_editor.h"

#include "boxes/background_box.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/file_utilities.h"
#include "lang/lang_keys.h"
#include "mainwindow.h"
#include "settings.h"
#include "settings/settings_common.h"
#include "storage/localstorage.h"
#include "ui/boxes/choose_font_box.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/color_editor.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/discrete_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/vertical_layout.h"
#include "window/themes/window_theme.h"
#include "window/themes/window_theme_editor_box.h"
#include "window/themes/window_themes_embedded.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_look.h"
#include "zengram/zengram_palette.h"
#include "zengram/zengram_settings.h"

#include "styles/style_boxes.h"
#include "styles/style_dialogs.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_window.h"

#include <QtCore/QSaveFile>

namespace Zengram {
namespace {

using Look::Values;
using Window::Theme::EmbeddedType;

constexpr auto kDefaultRadiusLarge = 16;
constexpr auto kDefaultRadiusSmall = 6;

enum class Tab {
	Colors,
	Bubbles,
	View,
	Background,
	Zen,
};

enum class ZenBackground {
	Horizon,
	Waves,
	None,
};

struct Preset {
	const char *english = nullptr;
	const char *russian = nullptr;
	std::optional<EmbeddedType> type;
};

[[nodiscard]] std::vector<Preset> Presets() {
	return {
		{ "ZEN", "ZEN", EmbeddedType::Zen },
		{ "ZEN Obsidian", "ZEN Обсидиан", EmbeddedType::ZenObsidian },
		{ "ZEN Depth", "ZEN Глубина", EmbeddedType::ZenDepth },
		{ "Zengram black", "Чёрная Zengram", std::nullopt },
		{ "Telegram night", "Ночная Telegram", EmbeddedType::Night },
		{ "Telegram day", "Дневная Telegram", EmbeddedType::Default },
	};
}

[[nodiscard]] QString CustomThemePath() {
	return cWorkingDir() + u"tdata/zengram-custom.tdesktop-theme"_q;
}

[[nodiscard]] QString BlackThemePath() {
	return cWorkingDir() + u"tdata/zengram-black.tdesktop-theme"_q;
}

class Editor final : public Ui::RpWidget {
public:
	Editor(QWidget*, not_null<Window::Controller*> window);

protected:
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;

private:
	void showTab(Tab tab);
	void fillColors(not_null<Ui::VerticalLayout*> container);
	void fillBubbles(not_null<Ui::VerticalLayout*> container);
	void fillView(not_null<Ui::VerticalLayout*> container);
	void fillBackground(not_null<Ui::VerticalLayout*> container);
	void fillZen(not_null<Ui::VerticalLayout*> container);

	void addZenBackground(not_null<Ui::VerticalLayout*> container);
	void addColor(
		not_null<Ui::VerticalLayout*> container,
		const Palette::RoleInfo &info);
	void addSlider(
		not_null<Ui::VerticalLayout*> container,
		QString title,
		int min,
		int max,
		int step,
		int current,
		QString suffix,
		Fn<void(Values&, int)> change);
	void addToggle(
		not_null<Ui::VerticalLayout*> container,
		QString title,
		bool Values::*field);
	void addChoice(
		not_null<Ui::VerticalLayout*> container,
		std::vector<QString> titles,
		int Values::*field);
	void addButton(
		not_null<Ui::VerticalLayout*> container,
		QString title,
		Fn<void()> callback);

	void changeLook(Fn<void(Values&)> change);
	void changeRole(Palette::Role role, QColor color);
	void rebase();
	void applyPreset(const Preset &preset);
	[[nodiscard]] QByteArray pack() const;
	void save();
	void exportTheme();
	void importTheme();
	void chooseFont();
	void closeWithConfirmation();
	void closeEditor();
	void updateControlsGeometry();

	const not_null<Window::Controller*> _window;
	object_ptr<Ui::CrossButton> _close;
	object_ptr<Ui::SettingsSlider> _tabs;
	object_ptr<Ui::ScrollArea> _scroll;
	object_ptr<Ui::PlainShadow> _leftShadow;
	object_ptr<Ui::PlainShadow> _topShadow;
	object_ptr<Ui::FlatButton> _save;

	std::unique_ptr<style::palette> _base;
	std::unique_ptr<style::palette> _working;
	Palette::Edits _edits;
	Ui::VerticalLayout *_inner = nullptr;
	QByteArray _savedPalette;
	Values _savedLook;
	rpl::event_stream<> _colorsChanged;
	bool _paletteDirty = false;

};

Editor::Editor(QWidget*, not_null<Window::Controller*> window)
: _window(window)
, _close(this, st::defaultMultiSelect.fieldCancel)
, _tabs(this, st::defaultTabsSlider)
, _scroll(this)
, _leftShadow(this)
, _topShadow(this)
, _save(this, Tr("Save theme", "Сохранить тему"), st::dialogsUpdateButton)
, _base(std::make_unique<style::palette>())
, _working(std::make_unique<style::palette>())
, _savedPalette(style::main_palette::save())
, _savedLook(Look::Current()) {
	_base->finalize(); // Assigning into an unfinalized palette keeps it unready.
	_working->finalize();
	rebase();

	_close->setClickedCallback([=] {
		closeWithConfirmation();
	});
	_close->show(anim::type::instant);

	_tabs->setSections({
		Tr("Colors", "Цвета"),
		Tr("Messages", "Сообщения"),
		Tr("View", "Вид"),
		Tr("Chat", "Фон"),
		u"ZEN"_q,
	});
	_tabs->sectionActivated(
	) | rpl::on_next([=](int index) {
		showTab(Tab(index));
	}, lifetime());

	_save->setClickedCallback([=] {
		save();
	});

	showTab(Tab::Colors);
	resizeToWidth(st::windowMinWidth);
}

void Editor::rebase() {
	*_base = *style::main_palette::get();
	*_working = *_base;
	_edits.clear();
	_colorsChanged.fire({});
}

void Editor::showTab(Tab tab) {
	auto content = object_ptr<Ui::VerticalLayout>(this);
	const auto raw = content.data();
	switch (tab) {
	case Tab::Colors: fillColors(raw); break;
	case Tab::Bubbles: fillBubbles(raw); break;
	case Tab::View: fillView(raw); break;
	case Tab::Background: fillBackground(raw); break;
	case Tab::Zen: fillZen(raw); break;
	}
	Ui::AddSkip(raw);
	_inner = _scroll->setOwnedWidget(std::move(content));
	_scroll->scrollToY(0);
	updateControlsGeometry();
}

void Editor::fillColors(not_null<Ui::VerticalLayout*> container) {
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(
		container,
		rpl::single(Tr("Start from", "Начать с пресета")));
	for (const auto &preset : Presets()) {
		addButton(container, Tr(preset.english, preset.russian), [=] {
			applyPreset(preset);
		});
	}
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(Tr("Colors", "Цвета")));
	for (const auto &info : Palette::Roles()) {
		addColor(container, info);
	}
	Ui::AddSkip(container);
	Ui::AddDividerText(container, rpl::single(Tr(
		"Each color recolors its whole group.",
		"Каждый цвет перекрашивает всю свою группу.")));
	Ui::AddSkip(container);
	addButton(container, Tr("Export to file…", "Экспорт в файл…"), [=] {
		exportTheme();
	});
	addButton(container, Tr("Import from file…", "Импорт из файла…"), [=] {
		importTheme();
	});
	addButton(
		container,
		Tr("All colors (advanced)…", "Все цвета (расширенный редактор)…"),
		[=] {
			save();
			const auto window = _window;
			Window::Theme::StartEditor(
				window,
				Window::Theme::Background()->themeObject().cloud);
		});
}

void Editor::fillBubbles(not_null<Ui::VerticalLayout*> container) {
	const auto &look = Look::Current();
	const auto px = Tr(" px", " пкс");
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(Tr("Layout", "Раскладка")));
	addToggle(
		container,
		Tr("All messages on the left", "Все сообщения слева"),
		&Values::allLeft);
	addToggle(
		container,
		Tr("Userpics next to messages", "Аватарки собеседников в чате"),
		&Values::chatUserpics);
	addSlider(
		container,
		Tr("Space between messages", "Расстояние между сообщениями"),
		0,
		24,
		2,
		look.gap,
		px,
		[](Values &values, int value) { values.gap = value; });
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(Tr("Message shape", "Вид сообщений")));
	addSlider(
		container,
		Tr("Corner radius", "Скругление"),
		0,
		24,
		1,
		(look.radiusLarge >= 0) ? look.radiusLarge : kDefaultRadiusLarge,
		px,
		[](Values &values, int value) { values.radiusLarge = value; });
	addSlider(
		container,
		Tr("Radius between grouped", "Скругление в группе подряд"),
		0,
		24,
		1,
		(look.radiusSmall >= 0) ? look.radiusSmall : kDefaultRadiusSmall,
		px,
		[](Values &values, int value) { values.radiusSmall = value; });
	addSlider(
		container,
		Tr("Own messages glow", "Свечение своих"),
		0,
		300,
		25,
		look.glow,
		u"%"_q,
		[](Values &values, int value) { values.glow = value; });
	addSlider(
		container,
		Tr("Shadow", "Тень"),
		0,
		100,
		10,
		look.shadow,
		u"%"_q,
		[](Values &values, int value) { values.shadow = value; });
	addSlider(
		container,
		Tr("Opacity", "Непрозрачность"),
		30,
		100,
		5,
		look.opacity,
		u"%"_q,
		[](Values &values, int value) { values.opacity = value; });
	Ui::AddSkip(container);
	addToggle(container, Tr("Message tail", "Хвостик у сообщения"), &Values::tails);
	addToggle(
		container,
		Tr("Thin outline", "Тонкая обводка"),
		&Values::outline);
	addToggle(
		container,
		Tr("Glow on own messages", "Свечение своих сообщений"),
		&Values::zenGlow);
	Ui::AddSkip(container);
	Ui::AddDividerText(container, rpl::single(Tr(
		"Glow needs ZEN effects.",
		"Для свечения нужны эффекты ZEN.")));
	addButton(container, Tr("Reset messages", "Сбросить сообщения"), [=] {
		changeLook([](Values &values) {
			const auto defaults = Values();
			values.allLeft = defaults.allLeft;
			values.chatUserpics = defaults.chatUserpics;
			values.gap = defaults.gap;
			values.radiusLarge = defaults.radiusLarge;
			values.radiusSmall = defaults.radiusSmall;
			values.glow = defaults.glow;
			values.shadow = defaults.shadow;
			values.opacity = defaults.opacity;
			values.tails = defaults.tails;
			values.outline = defaults.outline;
		});
		showTab(Tab::Bubbles);
	});
}

void Editor::fillView(not_null<Ui::VerticalLayout*> container) {
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(
		container,
		rpl::single(Tr("Userpic shape", "Форма аватарок")));
	addChoice(container, {
		Tr("Circle", "Круг"),
		Tr("Rounded square", "Скруглённый квадрат"),
		Tr("Square", "Квадрат"),
	}, &Values::userpicShape);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(
		container,
		rpl::single(Tr("Unread counters", "Счётчики непрочитанных")));
	addChoice(container, {
		Tr("Number", "Число"),
		Tr("Dot only", "Только точка"),
		Tr("Hidden", "Не показывать"),
	}, &Values::counters);
	Ui::AddDividerText(container, rpl::single(Tr(
		"Counters in the chat list. Mentions and reactions are always shown.",
		"Счётчики в списке чатов. Упоминания и реакции видны всегда.")));
}

void Editor::fillBackground(not_null<Ui::VerticalLayout*> container) {
	Ui::AddSkip(container);
	addSlider(
		container,
		Tr("Dim the background", "Затемнение фона"),
		0,
		90,
		5,
		Look::Current().dim,
		u"%"_q,
		[](Values &values, int value) { values.dim = value; });
	Ui::AddSkip(container);
	addButton(
		container,
		Tr("Chat wallpaper…", "Обои чата…"),
		[=] {
			if (const auto controller = _window->sessionController()) {
				controller->show(Box<BackgroundBox>(controller));
			}
		});
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(Tr("Winter", "Зима")));
	addToggle(container, Tr("Snow", "Снег"), &Values::winterSnow);
	addToggle(container, Tr("Garlands", "Гирлянды"), &Values::winterGarlands);
	Ui::AddSkip(container);
	Ui::AddDividerText(container, rpl::single(Tr(
		"In chats with any theme, from December to February.",
		"В чатах с любой темой, с декабря по февраль.")));
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(Tr("Text", "Текст")));
	addButton(container, Tr("Font…", "Шрифт…"), [=] {
		chooseFont();
	});
	Ui::AddSkip(container);
	Ui::AddDividerText(container, rpl::single(Tr(
		"Changing the font restarts Zengram.",
		"Смена шрифта перезапускает Zengram.")));
}

void Editor::fillZen(not_null<Ui::VerticalLayout*> container) {
	Ui::AddSkip(container);
	addToggle(
		container,
		Tr("ZEN effects in any theme", "Эффекты ZEN в любой теме"),
		&Values::zenAnywhere);
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(
		container,
		rpl::single(Tr("Chat background", "Фон чата")));
	addZenBackground(container);
	addSlider(
		container,
		Tr("Background brightness", "Яркость фона"),
		0,
		300,
		25,
		Look::Current().zenWaves,
		u"%"_q,
		[](Values &values, int value) { values.zenWaves = value; });
	addToggle(
		container,
		Tr("Pebble and ripples in empty chats", "Камешек и круги в пустом чате"),
		&Values::zenRipples);
	addToggle(
		container,
		Tr("Circle on a new message", "Круг от нового сообщения"),
		&Values::zenMessageRing);
	addToggle(
		container,
		Tr("Glow on own messages", "Свечение своих сообщений"),
		&Values::zenGlow);
	addToggle(
		container,
		Tr("Water drop sound", "Звук капли"),
		&Values::zenSound);
	addToggle(
		container,
		Tr("Surfacing transitions", "Всплытие при переходах"),
		&Values::zenSurfacing);
	Ui::AddSkip(container);
	Ui::AddDividerText(container, rpl::single(Tr(
		"ZEN themes don't need the first switch.",
		"В темах ZEN первый переключатель не нужен.")));
}

void Editor::addZenBackground(not_null<Ui::VerticalLayout*> container) {
	const auto &look = Look::Current();
	const auto group = std::make_shared<Ui::RadioenumGroup<ZenBackground>>(
		!look.zenWater
			? ZenBackground::None
			: look.zenWavesShown
			? ZenBackground::Waves
			: ZenBackground::Horizon);
	const auto add = [&](ZenBackground value, const QString &title) {
		container->add(
			object_ptr<Ui::Radioenum<ZenBackground>>(
				container,
				group,
				value,
				title,
				st::settingsSendType),
			st::settingsSendTypePadding);
	};
	add(ZenBackground::Horizon, Tr("Horizon", "Горизонт"));
	add(ZenBackground::Waves, Tr("Waves", "Волны"));
	add(ZenBackground::None, Tr("Nothing", "Ничего"));
	group->setChangedCallback([=](ZenBackground value) {
		changeLook([=](Values &values) {
			values.zenWater = (value != ZenBackground::None);
			values.zenWavesShown = (value == ZenBackground::Waves);
		});
	});
	Ui::AddSkip(container);
}

void Editor::addColor(
		not_null<Ui::VerticalLayout*> container,
		const Palette::RoleInfo &info) {
	const auto role = info.role;
	const auto title = Tr(info.english, info.russian);
	const auto button = container->add(object_ptr<Ui::SettingsButton>(
		container,
		rpl::single(title),
		st::settingsButtonNoIcon));
	const auto swatch = Ui::CreateChild<Ui::RpWidget>(button);
	swatch->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto size = st::zengramEditorSwatch;
	swatch->resize(size, size);
	button->sizeValue(
	) | rpl::on_next([=](QSize outer) {
		swatch->moveToRight(
			st::zengramEditorSwatchRight,
			(outer.height() - size) / 2,
			outer.width());
	}, swatch->lifetime());
	swatch->paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(swatch);
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(QPen(st::windowSubTextFg, st::lineWidth));
		p.setBrush(Palette::Read(*_working, role));
		const auto half = st::lineWidth / 2.;
		p.drawEllipse(QRectF(swatch->rect()).marginsRemoved(
			{ half, half, half, half }));
	}, swatch->lifetime());
	_colorsChanged.events(
	) | rpl::on_next([=] {
		swatch->update();
	}, swatch->lifetime());

	button->setClickedCallback([=] {
		const auto was = Palette::Read(*_working, role);
		const auto change = crl::guard(this, [=](QColor color) {
			changeRole(role, color);
		});
		_window->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setTitle(rpl::single(title));
			const auto editor = box->addRow(object_ptr<ColorEditor>(
				box,
				ColorEditor::Mode::RGBA,
				was));
			box->setWidth(editor->width());
			const auto saved = box->lifetime().make_state<bool>(false);
			editor->colorValue(
			) | rpl::skip(1) | rpl::on_next([=](QColor color) {
				change(color);
			}, editor->lifetime());
			const auto done = [=] {
				*saved = true;
				change(editor->color());
				box->closeBox();
			};
			editor->submitRequests(
			) | rpl::on_next(done, editor->lifetime());
			box->boxClosing(
			) | rpl::on_next([=] {
				if (!*saved) {
					change(was);
				}
			}, box->lifetime());
			box->setFocusCallback([=] {
				editor->setInnerFocus();
			});
			box->addButton(tr::lng_settings_save(), done);
			box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		}));
	});
}

void Editor::addSlider(
		not_null<Ui::VerticalLayout*> container,
		QString title,
		int min,
		int max,
		int step,
		int current,
		QString suffix,
		Fn<void(Values&, int)> change) {
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(title),
			st::defaultFlatLabel),
		st::zengramEditorSliderTitlePadding);
	auto made = Settings::MakeSliderWithLabel(
		container,
		st::settingsScale,
		st::settingsScaleLabel,
		st::normalFont->spacew * 2,
		st::settingsScaleLabel.style.font->width(u"300 px"_q),
		true);
	container->add(
		std::move(made.widget),
		st::zengramEditorSliderPadding);
	const auto slider = made.slider;
	const auto label = made.label;
	const auto text = [=](int value) {
		return QString::number(value) + suffix;
	};
	label->setText(text(current));
	slider->setAccessibleName(title);
	const auto count = (max - min) / step + 1;
	slider->setPseudoDiscrete(
		count,
		[=](int index) { return min + index * step; },
		current,
		[=](int value) {
			label->setText(text(value));
			changeLook([=](Values &values) { change(values, value); });
		});
}

void Editor::addToggle(
		not_null<Ui::VerticalLayout*> container,
		QString title,
		bool Values::*field) {
	const auto button = container->add(object_ptr<Ui::SettingsButton>(
		container,
		rpl::single(title),
		st::settingsButtonNoIcon));
	button->toggleOn(rpl::single(Look::Current().*field));
	button->toggledChanges(
	) | rpl::on_next([=](bool toggled) {
		changeLook([=](Values &values) { values.*field = toggled; });
	}, button->lifetime());
}

void Editor::addChoice(
		not_null<Ui::VerticalLayout*> container,
		std::vector<QString> titles,
		int Values::*field) {
	const auto group = std::make_shared<Ui::RadiobuttonGroup>(
		Look::Current().*field);
	for (auto i = 0; i != int(titles.size()); ++i) {
		container->add(
			object_ptr<Ui::Radiobutton>(
				container,
				group,
				i,
				titles[i],
				st::settingsSendType),
			st::settingsSendTypePadding);
	}
	group->setChangedCallback([=](int value) {
		changeLook([=](Values &values) { values.*field = value; });
	});
	Ui::AddSkip(container);
}

void Editor::addButton(
		not_null<Ui::VerticalLayout*> container,
		QString title,
		Fn<void()> callback) {
	container->add(object_ptr<Ui::SettingsButton>(
		container,
		rpl::single(title),
		st::settingsButtonNoIcon
	))->setClickedCallback(std::move(callback));
}

void Editor::changeLook(Fn<void(Values&)> change) {
	auto values = Look::Current();
	change(values);
	Look::Set(values);
}

void Editor::changeRole(Palette::Role role, QColor color) {
	_edits[role] = color;
	Palette::Apply(*_working, *_base, _edits);
	style::main_palette::apply(*_working);
	Window::Theme::Background()->appliedEditedPalette();
	_paletteDirty = true;
	_colorsChanged.fire({});
}

void Editor::applyPreset(const Preset &preset) {
	using namespace Window::Theme;
	const auto night = (preset.type != EmbeddedType::Default)
		&& (preset.type != EmbeddedType::DayBlue);
	auto &settings = Core::App().settings();
	if (settings.systemDarkModeEnabled()
		&& settings.systemDarkMode().value_or(night) != night) {
		// Following the system would refuse to change the mode.
		settings.setSystemDarkModeEnabled(false);
		Core::App().saveSettingsDelayed();
	}
	if (!preset.type) {
		const auto path = BlackThemePath();
		if (!QFile::exists(path)) {
			QDir().mkpath(cWorkingDir() + u"tdata"_q);
			QFile::copy(u":/gui/zengram-black.tdesktop-theme"_q, path);
			QFile::setPermissions(
				path,
				QFileDevice::ReadOwner | QFileDevice::WriteOwner);
		}
		if (Apply(path)) {
			KeepApplied();
		}
	} else {
		const auto &list = EmbeddedThemes();
		const auto i = ranges::find(
			list,
			*preset.type,
			&EmbeddedScheme::type);
		if (i == end(list)) {
			return;
		}
		if (IsNightMode() == night) {
			ApplyDefaultWithPath(i->path);
		} else {
			ToggleNightMode(i->path);
		}
		KeepApplied();
	}
	rebase();
	_savedPalette = style::main_palette::save();
	_paletteDirty = false;
}

QByteArray Editor::pack() const {
	return Window::Theme::CollectForExport(
		Palette::Content(*style::main_palette::get()),
		Look::Serialize(Look::Current()));
}

void Editor::save() {
	const auto bytes = pack();
	const auto path = CustomThemePath();
	QDir().mkpath(cWorkingDir() + u"tdata"_q);
	auto file = QSaveFile(path);
	if (bytes.isEmpty()
		|| !file.open(QIODevice::WriteOnly)
		|| file.write(bytes) != bytes.size()
		|| !file.commit()) {
		_window->showToast(tr::lng_theme_editor_error(tr::now));
		return;
	}
	if (Window::Theme::Apply(path)) {
		Window::Theme::KeepApplied();
	}
	rebase();
	_savedPalette = style::main_palette::save();
	_savedLook = Look::Current();
	_paletteDirty = false;
	_window->showToast(Tr("Theme saved", "Тема сохранена"));
}

void Editor::exportTheme() {
	FileDialog::GetWritePath(
		this,
		Tr("Export theme", "Экспорт темы"),
		u"Themes (*.tdesktop-theme)"_q,
		u"zengram.tdesktop-theme"_q,
		crl::guard(this, [=](const QString &path) {
			const auto bytes = pack();
			auto file = QFile(path);
			if (bytes.isEmpty()
				|| !file.open(QIODevice::WriteOnly)
				|| file.write(bytes) != bytes.size()) {
				_window->showToast(tr::lng_theme_editor_error(tr::now));
				return;
			}
			_window->showToast(tr::lng_theme_editor_done(tr::now));
		}));
}

void Editor::importTheme() {
	FileDialog::GetOpenPath(
		this,
		Tr("Import theme", "Импорт темы"),
		u"Theme files (*.tdesktop-theme *.tdesktop-palette)"_q,
		crl::guard(this, [=](FileDialog::OpenResult &&result) {
			if (result.paths.isEmpty()) {
				return;
			}
			if (Window::Theme::Apply(result.paths.front())) {
				Window::Theme::KeepApplied();
			}
			rebase();
			_savedPalette = style::main_palette::save();
			_savedLook = Look::Current();
			_paletteDirty = false;
			showTab(Tab(_tabs->activeSection()));
		}));
}

void Editor::chooseFont() {
	const auto settings = &Core::App().settings();
	const auto generateBg = [] {
		const auto size = st::boxWidth;
		const auto ratio = style::DevicePixelRatio();
		auto result = QImage(
			QSize(size, size) * ratio,
			QImage::Format_ARGB32_Premultiplied);
		result.setDevicePixelRatio(ratio);
		result.fill(st::windowBg->c);
		return result;
	};
	_window->show(Box(
		Ui::ChooseFontBox,
		generateBg,
		settings->customFontFamily(),
		[=](QString chosen) {
			settings->setCustomFontFamily(chosen);
			Local::writeSettings();
			Core::Restart();
		}));
}

void Editor::closeWithConfirmation() {
	const auto changed = _paletteDirty || !(Look::Current() == _savedLook);
	if (!changed) {
		closeEditor();
		return;
	}
	const auto keep = crl::guard(this, [=](Fn<void()> &&close) {
		close();
		save();
		closeEditor();
	});
	const auto discard = crl::guard(this, [=](Fn<void()> &&close) {
		close();
		if (_paletteDirty) {
			if (style::main_palette::load(_savedPalette)) {
				Window::Theme::Background()->appliedEditedPalette();
			}
		}
		Look::Set(_savedLook);
		closeEditor();
	});
	_window->show(Ui::MakeConfirmBox({
		.text = rpl::single(Tr(
			"Save the changes to the theme?",
			"Сохранить изменения темы?")),
		.confirmed = keep,
		.cancelled = discard,
		.confirmText = tr::lng_settings_save(),
		.cancelText = rpl::single(Tr("Discard", "Не сохранять")),
	}));
}

void Editor::closeEditor() {
	_window->showRightColumn(nullptr);
}

void Editor::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), st::dialogsBg);
	p.setFont(st::boxTitleFont);
	p.setPen(st::windowFg);
	Ui::DrawTextLeft(
		p,
		st::themeEditorMargin.left(),
		st::themeEditorMargin.top(),
		width(),
		Tr("Theme editor", "Редактор темы"));
}

void Editor::resizeEvent(QResizeEvent *e) {
	updateControlsGeometry();
}

void Editor::updateControlsGeometry() {
	_close->moveToRight(0, 0);
	_tabs->resizeToWidth(width());
	_tabs->moveToLeft(0, st::zengramEditorTabsTop);
	const auto top = _tabs->y() + _tabs->height();
	_topShadow->resize(width() - st::lineWidth, st::lineWidth);
	_topShadow->moveToLeft(st::lineWidth, top);
	_leftShadow->resize(st::lineWidth, height());
	_leftShadow->moveToLeft(0, 0);
	_save->resizeToWidth(width());
	const auto scrollHeight = std::max(height() - top - _save->height(), 0);
	_scroll->setGeometry(0, top, width(), scrollHeight);
	if (_inner) {
		_inner->resizeToWidth(width());
	}
	_save->moveToLeft(0, top + scrollHeight);
}

} // namespace

void ShowThemeEditor(not_null<Window::Controller*> window) {
	window->showRightColumn(Box<Editor>(window));
}

} // namespace Zengram
