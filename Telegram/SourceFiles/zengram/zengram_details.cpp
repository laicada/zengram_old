/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_details.h"

#include "apiwrap.h"
#include "base/base_file_utilities.h"
#include "base/unixtime.h"
#include "chat_helpers/tabbed_selector.h"
#include "data/data_document.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/stickers/data_stickers.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/show.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "window/window_session_controller.h"
#include "zengram/zengram_settings.h"
#include "zengram/zengram_login_code.h"
#include "zengram/zengram_names.h"

#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>

#include "styles/style_menu_icons.h"

namespace Zengram {
namespace {

constexpr auto kMaxNameInFile = 48;

struct RegistrationPoint {
	int64 id = 0; // In millions.
	int month = 0; // Months since January of year 0.
};

[[nodiscard]] constexpr RegistrationPoint Point(
		int64 id,
		int year,
		int month) {
	return { id, year * 12 + (month - 1) };
}

// Ids grow with time, this is when they were given. Smoothed data of
// https://github.com/Jobians/telegram-id-age and
// https://github.com/bisnuray/telegram-account-age.
constexpr auto kRegistration = std::array{
	Point(0, 2013, 8),
	Point(3, 2013, 11),
	Point(8, 2013, 12),
	Point(24, 2014, 2),
	Point(45, 2014, 5),
	Point(55, 2014, 9),
	Point(101, 2015, 3),
	Point(117, 2015, 7),
	Point(134, 2015, 10),
	Point(152, 2016, 1),
	Point(182, 2016, 4),
	Point(225, 2016, 6),
	Point(279, 2016, 9),
	Point(298, 2016, 12),
	Point(353, 2017, 2),
	Point(400, 2017, 7),
	Point(616, 2018, 6),
	Point(728, 2018, 12),
	Point(805, 2019, 7),
	Point(1054, 2020, 2),
	Point(1228, 2020, 7),
	Point(1382, 2020, 9),
	Point(1660, 2021, 2),
	Point(1800, 2021, 6),
	Point(1974, 2021, 10),
	Point(5023, 2021, 12),
	Point(5170, 2022, 3),
	Point(5350, 2022, 5),
	Point(5500, 2022, 7),
	Point(5700, 2022, 10),
	Point(5850, 2023, 1),
	Point(6000, 2023, 4),
	Point(6200, 2023, 5),
	Point(6400, 2023, 10),
	Point(6600, 2023, 12),
	Point(6800, 2024, 1),
	Point(7000, 2024, 3),
	Point(7200, 2024, 6),
	Point(7400, 2024, 9),
	Point(7600, 2025, 1),
	Point(7850, 2025, 4),
	Point(8100, 2025, 7),
	Point(8350, 2025, 10),
	Point(8550, 2025, 12),
	Point(8650, 2026, 4),
	Point(8800, 2026, 6),
	Point(8980, 2026, 9),
};

// Since 2021 several ranges of ids are given out at the same time.
constexpr auto kPreciseTill = int64(1974);
constexpr auto kImpreciseMonths = 6;

[[nodiscard]] int CurrentMonth() {
	const auto today = QDate::currentDate();
	return today.year() * 12 + today.month() - 1;
}

[[nodiscard]] QString MonthText(int month) {
	return langMonthOfYearFull(month % 12 + 1, month / 12);
}

[[nodiscard]] QString EstimateRegistration(int64 id) {
	const auto now = CurrentMonth();
	const auto millions = id / 1'000'000;
	const auto next = ranges::find_if(
		kRegistration,
		[&](const RegistrationPoint &point) { return point.id > millions; });
	if (next == end(kRegistration)) {
		const auto from = kRegistration.back().month / 12;
		return (now / 12 > from)
			? Tr("%1 or later", "%1 или позже").arg(from)
			: QString::number(from);
	}
	const auto previous = next - 1;
	const auto month = previous->month
		+ int((next->month - previous->month)
			* (id - previous->id * 1'000'000)
			/ ((next->id - previous->id) * 1'000'000));
	if (millions < kPreciseTill) {
		return MonthText(month);
	}
	const auto from = (month - kImpreciseMonths) / 12;
	const auto till = std::min(month + kImpreciseMonths, now) / 12;
	return (from < till)
		? (QString::number(from)
			+ QString::fromUtf8("–")
			+ QString::number(till))
		: QString::number(from);
}

[[nodiscard]] QString PeerFileName(not_null<PeerData*> peer) {
	if (NameHidden(peer)) {
		return QString(); // The file name is seen when it is being saved.
	}
	const auto name = peer->isSelf()
		? tr::lng_saved_messages(tr::now)
		: peer->name();
	auto result = name.simplified().mid(0, kMaxNameInFile);
	if (!result.isEmpty() && result.back().isHighSurrogate()) {
		result.chop(1); // Don't leave a half of an emoji.
	}
	while (result.startsWith('.')) {
		result.remove(0, 1);
	}
	result = result.trimmed();
	return result.isEmpty()
		? QString()
		: base::FileNameFromUserString(result);
}

[[nodiscard]] bool IsAutomaticName(const QString &name) {
	static const auto kExpression = QRegularExpression(
		u"^(photo|video|audio|voice|round|image|animation|file|doc)"
		"(_\\d+)?_\\d{4}-\\d{2}-\\d{2}_\\d{2}-\\d{2}-\\d{2}"
		"( \\(\\d+\\))?(\\.\\w+)?$"_q);
	return name.isEmpty()
		|| name.startsWith('.')
		|| kExpression.match(name).hasMatch();
}

} // namespace

bool ConfirmSticker(
		std::shared_ptr<Ui::Show> show,
		not_null<DocumentData*> sticker,
		Fn<void()> send) {
	const auto info = sticker->sticker();
	if (!Enabled(Option::ConfirmStickers)
		|| !info
		|| info->setType == Data::StickersType::Emoji) {
		return false;
	}
	show->showBox(Ui::MakeConfirmBox({
		.text = Tr("Send the sticker %1?", "Отправить стикер %1?").arg(
			info->alt).replace(u" ?"_q, u"?"_q),
		.confirmed = [=](Fn<void()> close) {
			close();
			send();
		},
		.confirmText = tr::lng_send_button(),
	}));
	return true;
}

bool ConfirmSticker(
		std::shared_ptr<Ui::Show> show,
		const ChatHelpers::FileChosen &chosen,
		Fn<void(ChatHelpers::FileChosen)> send) {
	if (chosen.zengramConfirmed
		|| chosen.needsCaption
		|| chosen.options.scheduled) {
		return false;
	}
	auto copy = chosen;
	copy.zengramConfirmed = true;
	// The panel is hidden by then, there is nothing to fly from.
	copy.messageSendingFrom = {};
	return ConfirmSticker(std::move(show), chosen.document, [=] {
		send(copy);
	});
}

QString FormatMessageTime(const QTime &time) {
	const auto locale = QLocale();
	auto format = locale.timeFormat(QLocale::ShortFormat);
	const auto minutes = format.lastIndexOf('m');
	if (!Enabled(Option::ShowSeconds)
		|| minutes < 0
		|| format.contains('s')) {
		return locale.toString(time, QLocale::ShortFormat);
	}
	const auto separator = format.contains('.') ? u".ss"_q : u":ss"_q;
	format.insert(minutes + 1, separator);
	return locale.toString(time, format);
}

QString FormatCount(int64 count) {
	return Enabled(Option::ExactCounts)
		? Lang::FormatCountDecimal(count)
		: Lang::FormatCountToShort(count).string;
}

QString SavePrefix(const QString &prefix, const HistoryItem *item) {
	if (!item || !Enabled(Option::ClearFileNames)) {
		return prefix;
	}
	const auto name = PeerFileName(item->history()->peer);
	return name.isEmpty() ? prefix : name;
}

TimeId SaveTime(TimeId time, const HistoryItem *item) {
	return (item && Enabled(Option::ClearFileNames) && item->date() > 0)
		? item->date()
		: time;
}

QString SaveFileName(const QString &name, const HistoryItem *item) {
	if (!item
		|| !Enabled(Option::ClearFileNames)
		|| !IsAutomaticName(name)) {
		return name;
	}
	const auto prefix = SavePrefix(QString(), item);
	if (prefix.isEmpty()) {
		return name;
	}
	const auto dot = name.lastIndexOf('.');
	return prefix
		+ base::unixtime::parse(item->date()).toString(
			u"_yyyy-MM-dd_HH-mm-ss"_q)
		+ ((dot >= 0) ? name.mid(dot) : QString());
}

void AddToBeginningAction(
		not_null<PeerData*> peer,
		not_null<Window::SessionController*> controller,
		const Ui::Menu::MenuCallback &addAction) {
	const auto history = peer->owner().historyLoaded(peer);
	if (!Enabled(Option::ToBeginning) || !history || peer->isForum()) {
		return;
	}
	const auto weak = base::make_weak(controller);
	addAction(Tr("To the beginning", "К началу чата"), [=] {
		// Telegram appeared in August 2013, nothing can be older.
		peer->session().api().resolveJumpToDate(
			history,
			QDate(2013, 8, 1),
			[=](not_null<PeerData*> found, MsgId id) {
				const auto strong = weak.get();
				if (!strong) {
					return;
				} else if (id == ShowAtUnreadMsgId) {
					strong->showToast(Tr(
						"There are no messages here.",
						"Здесь нет сообщений."));
					return;
				}
				strong->showPeerHistory(
					found,
					Window::SectionShow::Way::Forward,
					id);
			});
	}, &st::menuIconShowInChat);
}

QString RegistrationText(not_null<UserData*> user) {
	if (!Enabled(Option::ShowRegistration) || user->isServiceUser()) {
		return QString();
	}
	const auto title = Tr("registered: ", "регистрация: ");
	if (const auto year = user->registrationYear()) {
		// Telegram itself tells it for those who write to you first.
		return title + langMonthOfYearFull(user->registrationMonth(), year);
	}
	return title
		+ QString::fromUtf8("≈ ")
		+ EstimateRegistration(int64(peerToUser(user->id).bare));
}

bool IsMembersChange(
		UserId self,
		PeerId from,
		const MTPMessageAction &action) {
	const auto fromSelf = (from == peerFromUser(self));
	return action.match([&](const MTPDmessageActionChatAddUser &data) {
		return !ranges::contains(data.vusers().v, self, [](const auto &id) {
			return UserId(id);
		});
	}, [&](const MTPDmessageActionChatDeleteUser &data) {
		return (UserId(data.vuser_id()) != self);
	}, [&](const MTPDmessageActionChatJoinedByLink &) {
		return !fromSelf;
	}, [&](const MTPDmessageActionChatJoinedByRequest &) {
		return !fromSelf;
	}, [&](const MTPDmessageActionChatJoinedViaCommunity &) {
		return !fromSelf;
	}, [](const auto &) {
		return false;
	});
}

bool IsServiceNoise(not_null<const HistoryItem*> item) {
	if (!item->isService() || !Enabled(Option::HideServiceNoise)) {
		return false;
	}
	const auto peer = item->history()->peer;
	if (!peer->isChat() && !peer->isMegagroup()) {
		return false;
	} else if (item->Has<HistoryServicePinned>()) {
		return true;
	}
	const auto data = item->Get<HistoryServiceData>();
	return data && data->membersChange;
}

QString NotificationCode(not_null<const HistoryItem*> item) {
	const auto peer = item->history()->peer;
	if (!Enabled(Option::CopyCode)
		|| item->out()
		|| item->isService()
		|| !peer->isUser()) {
		return QString();
	}
	return FindLoginCode(
		item->originalText().text,
		peer->isNotificationsUser() || peer->isVerifyCodes());
}

QString CopyCodeActionId() {
	return u"zengramCopyCode"_q;
}

QString CopyCodeText() {
	return Tr("Copy code", "Скопировать код");
}

} // namespace Zengram
