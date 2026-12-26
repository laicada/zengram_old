/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_layout.h"

#include "core/shortcuts.h"
#include "lang/lang_instance.h"
#include "ui/text/text_entity.h"
#include "ui/widgets/fields/input_field.h"
#include "zengram/zengram_layout_text.h"
#include "zengram/zengram_settings.h"

#include <QtWidgets/QMenu>
#include <QtWidgets/QTextEdit>

#ifdef Q_OS_WIN
#include <windows.h>
#endif // Q_OS_WIN

namespace Zengram {
namespace {

using LayoutText::Layout;

struct Variant {
	QString text;
	Layout layout = Layout::English;
};

struct State {
	std::vector<Variant> variants; // The last one is what was typed.
	int index = 0;
};

#ifdef Q_OS_WIN
[[nodiscard]] std::optional<Layout> LayoutFromHandle(HKL handle) {
	const auto language = LOWORD(reinterpret_cast<UINT_PTR>(handle));
	switch (PRIMARYLANGID(language)) {
	case LANG_ENGLISH: return Layout::English;
	case LANG_RUSSIAN: return Layout::Russian;
	case LANG_UKRAINIAN: return Layout::Ukrainian;
	}
	return std::nullopt;
}

[[nodiscard]] std::vector<HKL> InstalledHandles() {
	const auto count = GetKeyboardLayoutList(0, nullptr);
	if (count <= 0) {
		return {};
	}
	auto result = std::vector<HKL>(count);
	const auto filled = GetKeyboardLayoutList(count, result.data());
	result.resize(std::clamp(filled, 0, count));
	return result;
}
#endif // Q_OS_WIN

// To continue typing in the right layout.
void SwitchKeyboard(Layout layout) {
#ifdef Q_OS_WIN
	if (LayoutFromHandle(GetKeyboardLayout(0)) == layout) {
		return;
	}
	for (const auto handle : InstalledHandles()) {
		if (LayoutFromHandle(handle) == layout) {
			ActivateKeyboardLayout(handle, 0);
			return;
		}
	}
#endif // Q_OS_WIN
}

// The more probable one goes first.
[[nodiscard]] std::vector<Layout> CyrillicLayouts() {
	auto result = std::vector<Layout>();
#ifdef Q_OS_WIN
	for (const auto handle : InstalledHandles()) {
		const auto layout = LayoutFromHandle(handle);
		if (layout
			&& (*layout != Layout::English)
			&& !ranges::contains(result, *layout)) {
			result.push_back(*layout);
		}
	}
#endif // Q_OS_WIN
	const auto ukrainian = Lang::GetInstance().id().startsWith(u"uk"_q);
	if (result.empty()) {
		result.push_back(Layout::Russian);
		if (ukrainian) {
			result.push_back(Layout::Ukrainian);
		}
	}
	if (ukrainian) {
		ranges::stable_partition(result, [](Layout layout) {
			return (layout == Layout::Ukrainian);
		});
	}
	return result;
}

// Names in mentions, links and emoji must not be changed.
[[nodiscard]] LayoutText::Ranges SkipRanges(const TextWithTags &text) {
	auto result = LayoutText::Ranges();
	for (const auto &tag : text.tags) {
		for (const auto &id : TextUtilities::SplitTags(tag.id)) {
			if (Ui::InputField::IsValidMarkdownLink(id)
				|| Ui::InputField::IsCustomEmojiLink(id)) {
				result.push_back({ tag.offset, tag.offset + tag.length });
				break;
			}
		}
	}
	return result;
}

[[nodiscard]] State ComputeState(
		const TextWithTags &text,
		int selectedFrom,
		int selectedTill) {
	const auto selected = (selectedTill > selectedFrom);
	const auto skip = SkipRanges(text);
	auto run = selected
		? LayoutText::WholeRun(
			text.text.mid(selectedFrom, selectedTill - selectedFrom))
		: LayoutText::FindRun(text.text, skip);
	if (!run) {
		return {};
	} else if (selected) {
		run->from += selectedFrom;
		run->till += selectedFrom;
	}
	auto result = State();
	const auto cyrillic = CyrillicLayouts();
	for (const auto layout : cyrillic) {
		auto converted = LayoutText::Convert(text.text, *run, layout, skip);
		if (converted != text.text
			&& !ranges::contains(
				result.variants,
				converted,
				&Variant::text)) {
			result.variants.push_back({
				std::move(converted),
				run->latin ? layout : Layout::English,
			});
		}
	}
	if (!result.variants.empty()) {
		result.variants.push_back({
			text.text,
			run->latin ? Layout::English : cyrillic.front(),
		});
	}
	return result;
}

void Fix(not_null<Ui::InputField*> field, not_null<State*> state) {
	const auto now = field->getTextWithTags();
	const auto cursor = field->textCursor();
	const auto anchor = cursor.anchor();
	const auto position = cursor.position();
	const auto repeated = !state->variants.empty()
		&& (state->variants[state->index].text == now.text);
	if (repeated) {
		state->index = (state->index + 1) % int(state->variants.size());
	} else {
		// Positions in the field differ from the ones in the text.
		const auto offset = [&](int till) {
			return till
				? int(field->getTextWithTagsPart(0, till).text.size())
				: 0;
		};
		const auto from = offset(cursor.selectionStart());
		const auto till = cursor.hasSelection()
			? offset(cursor.selectionEnd())
			: from;
		*state = ComputeState(
			now,
			from,
			std::min(till, int(now.text.size())));
		if (state->variants.empty()) {
			return;
		}
	}
	const auto &variant = state->variants[state->index];

	// The length is always the same, so the tags stay in their places.
	field->setTextWithTags(
		{ variant.text, now.tags },
		Ui::InputField::HistoryAction::NewEntry);
	auto restored = field->textCursor();
	restored.setPosition(anchor);
	restored.setPosition(position, QTextCursor::KeepAnchor);
	field->setTextCursor(restored);
	SwitchKeyboard(variant.layout);
}

} // namespace

void InitFieldLayoutFix(not_null<Ui::InputField*> field) {
	const auto state = field->lifetime().make_state<State>();

	Shortcuts::Requests(
	) | rpl::filter([=] {
		return Enabled(Option::FixLayout)
			&& field->rawTextEdit()->hasFocus()
			&& !field->rawTextEdit()->isReadOnly();
	}) | rpl::on_next([=](not_null<Shortcuts::Request*> request) {
		using Command = Shortcuts::Command;
		request->check(Command::ZengramFixLayout, 1) && request->handle([=] {
			Fix(field, state);
			return true;
		});
	}, field->lifetime());

	const auto weak = QPointer<Ui::InputField>(field.get());
	field->addContextMenuHook([=](Ui::InputField::ContextMenuRequest request) {
		if (!Enabled(Option::FixLayout)
			|| !weak
			|| weak->getLastText().trimmed().isEmpty()) {
			return;
		}
		request.menu->addSeparator();
		request.menu->addAction(
			Tr("Fix keyboard layout", "Исправить раскладку"),
			[=] {
				if (weak) {
					Fix(weak.data(), state);
				}
			});
	});
}

} // namespace Zengram
