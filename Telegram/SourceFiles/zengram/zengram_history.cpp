/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_history.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "chat_helpers/compose/compose_show.h"
#include "history/view/history_view_schedule_box.h"
#include "menu/menu_send.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/vertical_list.h"
#include "zengram/zengram_settings.h"

#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"

namespace Zengram {
namespace {

using Key = std::pair<uint64, FullMsgId>;

struct Version {
	TimeId date = 0;
	TextWithEntities text;
};

struct Store {
	base::flat_map<Key, TimeId> deleted;
	base::flat_map<Key, std::vector<Version>> edits;
};

[[nodiscard]] Store &Instance() {
	static auto result = Store();
	return result;
}

[[nodiscard]] Key KeyFor(not_null<const HistoryItem*> item) {
	return { item->history()->session().uniqueId(), item->fullId() };
}

[[nodiscard]] QString FormatDate(TimeId date) {
	return langDateTime(base::unixtime::parse(date));
}

[[nodiscard]] TimeId CurrentVersionDate(not_null<const HistoryItem*> item) {
	if (const auto edited = item->Get<HistoryMessageEdited>()) {
		if (edited->date > 0) {
			return edited->date;
		}
	}
	return item->date();
}

void EditHistoryBox(
		not_null<Ui::GenericBox*> box,
		std::vector<Version> versions,
		Version current) {
	box->setTitle(rpl::single(Tr("Edit history", "История правок")));
	box->setWidth(st::boxWideWidth);
	versions.push_back(std::move(current));
	const auto container = box->verticalLayout();
	const auto count = int(versions.size());
	for (auto i = 0; i != count; ++i) {
		const auto &version = versions[i];
		const auto last = (i + 1 == count);
		const auto title = FormatDate(version.date)
			+ (last ? Tr(" (now)", " (сейчас)") : QString());
		Ui::AddSubsectionTitle(container, rpl::single(title));
		const auto text = version.text.text.isEmpty()
			? Tr("(no text)", "(без текста)")
			: version.text.text;
		const auto label = box->addRow(
			object_ptr<Ui::FlatLabel>(box, text, st::boxLabel));
		label->setSelectable(true);
		Ui::AddSkip(container);
	}
	box->addButton(tr::lng_close(), [=] {
		box->closeBox();
	});
}

} // namespace

bool KeepDeletedMessage(not_null<HistoryItem*> item) {
	if (!Enabled(Option::KeepDeleted)
		|| !item->isRegular()
		|| item->isService()) {
		return false;
	}
	auto &deleted = Instance().deleted;
	const auto key = KeyFor(item);
	if (!deleted.contains(key)) {
		deleted.emplace(key, base::unixtime::now());
		item->history()->owner().requestItemViewRefresh(item);
	}
	return true;
}

bool IsDeletedKept(not_null<const HistoryItem*> item) {
	const auto &deleted = Instance().deleted;
	return !deleted.empty() && deleted.contains(KeyFor(item));
}

void RememberEdit(
		not_null<HistoryItem*> item,
		const TextWithEntities &newText) {
	if (!Enabled(Option::KeepEdits)
		|| !item->isRegular()
		|| item->isService()) {
		return;
	}
	const auto &old = item->readableText();
	if (item->originalText().text == newText.text) {
		return;
	}
	Instance().edits[KeyFor(item)].push_back({
		.date = CurrentVersionDate(item),
		.text = old,
	});
}

bool HasEditHistory(not_null<const HistoryItem*> item) {
	const auto &edits = Instance().edits;
	return !edits.empty() && edits.contains(KeyFor(item));
}

void AddEditHistoryAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		std::shared_ptr<Ui::Show> show) {
	const auto &edits = Instance().edits;
	const auto i = edits.find(KeyFor(item));
	if (i == end(edits) || i->second.empty()) {
		return;
	}
	auto versions = i->second;
	auto current = Version{
		.date = CurrentVersionDate(item),
		.text = item->readableText(),
	};
	menu->addAction(Tr("Edit history", "История правок"), [=] {
		show->showBox(Box(EditHistoryBox, versions, current));
	}, &st::menuIconEdit);
}

void AddMessageIdAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item) {
	if (!Enabled(Option::ShowIds) || !item->isRegular()) {
		return;
	}
	const auto id = QString::number(item->id.bare);
	menu->addAction(u"ID: "_q + id, [=] {
		QGuiApplication::clipboard()->setText(id);
	}, &st::menuIconCopy);
}

void AddRemindAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		std::shared_ptr<ChatHelpers::Show> show) {
	if (!item->isRegular()
		|| item->isService()
		|| !item->allowsForward()
		|| item->history()->peer->isSelf()) {
		return;
	}
	const auto session = &item->history()->session();
	const auto itemId = item->fullId();
	menu->addAction(Tr("Remind me", "Напомнить"), [=] {
		const auto self = session->user();
		const auto send = [=](Api::SendOptions options) {
			const auto item = session->data().message(itemId);
			if (!item || !options.scheduled) {
				return;
			}
			auto action = Api::SendAction(
				session->data().history(self),
				options);
			action.clearDraft = false;
			session->api().forwardMessages(
				Data::ResolvedForwardDraft{ .items = { item } },
				action,
				[=] {
					show->showToast(Tr(
						"Reminder set: it will come to Saved Messages.",
						"Напоминание придёт в «Избранное»."));
				});
		};
		show->showBox(HistoryView::PrepareScheduleBox(
			session,
			show,
			SendMenu::Details{
				.type = SendMenu::Type::Reminder,
				.barePeerId = self->id.value,
			},
			send));
	}, &st::menuIconSchedule);
}

} // namespace Zengram
