/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_runes.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_drafts.h"
#include "data/data_histories.h"
#include "data/data_media_types.h"
#include "data/data_premium_limits.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/effects/ripple_animation.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/painter.h"
#include "ui/toast/toast.h"
#include "ui/ui_utility.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "ui/vertical_list.h"
#include "zengram/zengram_account.h"
#include "zengram/zengram_runes_codec.h"
#include "zengram/zengram_settings.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Zengram {
namespace {

using RunesCodec::Kind;
using RunesCodec::Mark;
using RunesCodec::MarkType;

constexpr auto kRevealDuration = crl::time(700);
constexpr auto kLockDuration = crl::time(160);
constexpr auto kMaxWords = 5;
constexpr auto kMaxLinkLength = 1024;
constexpr auto kMaxLanguageLength = 64;

// The same text takes a few characters more or less each time.
constexpr auto kLengthMargin = 64;
constexpr auto kMinPartLength = 256;

[[nodiscard]] QString ListName() {
	return u"runes"_q;
}

[[nodiscard]] QString KeysName() {
	return u"runes_keys"_q;
}

[[nodiscard]] QString PeerKey(not_null<PeerData*> peer) {
	return QString::number(peer->id.value);
}

// The same for both sides of the chat.
[[nodiscard]] QByteArray ChatSalt(not_null<PeerData*> peer) {
	if (const auto user = peer->asUser()) {
		const auto a = peerToUser(user->id).bare;
		const auto b = user->session().userId().bare;
		return "user "
			+ QByteArray::number(qulonglong(std::min(a, b)))
			+ ' '
			+ QByteArray::number(qulonglong(std::max(a, b)));
	} else if (const auto chat = peer->asChat()) {
		return "chat " + QByteArray::number(
			qulonglong(peerToChat(chat->id).bare));
	}
	return "channel " + QByteArray::number(
		qulonglong(peerToChannel(peer->id).bare));
}

// Keys are kept newest first, so that messages with a previous word stay
// readable. Only keys are stored, not the words.
[[nodiscard]] std::vector<QByteArray> ParseKeys(const QString &value) {
	auto result = std::vector<QByteArray>();
	for (const auto &part : value.split(',', Qt::SkipEmptyParts)) {
		result.push_back(QByteArray::fromBase64(part.toLatin1()));
	}
	return result;
}

[[nodiscard]] QString SerializeKeys(const std::vector<QByteArray> &keys) {
	auto parts = QStringList();
	for (const auto &key : keys) {
		parts.push_back(QString::fromLatin1(key.toBase64()));
	}
	return parts.join(',');
}

[[nodiscard]] std::vector<QByteArray> ChatKeys(not_null<PeerData*> peer) {
	const auto session = &peer->session();
	auto result = ParseKeys(Text(session, KeysName(), PeerKey(peer)));
	if (result.empty()) {
		// The group became a supergroup, the word is still the same.
		if (const auto from = peer->migrateFrom()) {
			return ParseKeys(Text(session, KeysName(), PeerKey(from)));
		}
	}
	return result;
}

[[nodiscard]] bool HasSecretWord(not_null<PeerData*> peer) {
	return !ChatKeys(peer).empty();
}

// This chat first, then the others: a message could be forwarded here.
[[nodiscard]] std::vector<QByteArray> KeysForReading(
		not_null<PeerData*> peer) {
	auto result = ChatKeys(peer);
	for (const auto &value : Texts(&peer->session(), KeysName())) {
		for (auto &key : ParseKeys(value)) {
			if (!ranges::contains(result, key)) {
				result.push_back(std::move(key));
			}
		}
	}
	return result;
}

// Loaded messages with a secret word, to read them again when a word is
// added or removed.
[[nodiscard]] base::flat_set<FullMsgId> &SecretMessages(
		not_null<Main::Session*> session) {
	static auto all = base::flat_map<uint64, base::flat_set<FullMsgId>>();
	return all[session->uniqueId()];
}

void ReadSecretMessagesAgain(not_null<Main::Session*> session) {
	const auto ids = base::take(SecretMessages(session));
	for (const auto &id : ids) {
		if (const auto item = session->data().message(id)) {
			item->runesKeysChanged();
		}
	}
}

[[nodiscard]] std::optional<MarkType> ToMarkType(EntityType type) {
	switch (type) {
	case EntityType::Bold: return MarkType::Bold;
	case EntityType::Italic: return MarkType::Italic;
	case EntityType::Underline: return MarkType::Underline;
	case EntityType::StrikeOut: return MarkType::StrikeOut;
	case EntityType::Code: return MarkType::Code;
	case EntityType::Pre: return MarkType::Pre;
	case EntityType::Blockquote: return MarkType::Blockquote;
	case EntityType::Spoiler: return MarkType::Spoiler;
	case EntityType::CustomUrl: return MarkType::Link;
	default: return std::nullopt;
	}
}

[[nodiscard]] EntityType FromMarkType(MarkType type) {
	switch (type) {
	case MarkType::Bold: return EntityType::Bold;
	case MarkType::Italic: return EntityType::Italic;
	case MarkType::Underline: return EntityType::Underline;
	case MarkType::StrikeOut: return EntityType::StrikeOut;
	case MarkType::Code: return EntityType::Code;
	case MarkType::Pre: return EntityType::Pre;
	case MarkType::Blockquote: return EntityType::Blockquote;
	case MarkType::Spoiler: return EntityType::Spoiler;
	case MarkType::Link: return EntityType::CustomUrl;
	}
	Unexpected("Type in Zengram::FromMarkType.");
}

// The server does not check these links, and the app has internal ones.
[[nodiscard]] bool GoodLink(const QString &url) {
	if (url.size() > kMaxLinkLength) {
		return false;
	}
	const auto starts = [&](const QString &with) {
		return url.startsWith(with, Qt::CaseInsensitive);
	};
	return starts(u"https://"_q)
		|| starts(u"http://"_q)
		|| starts(u"tg://"_q);
}

[[nodiscard]] RunesCodec::Content ToContent(const TextWithEntities &text) {
	auto result = RunesCodec::Content{ .text = text.text };
	for (const auto &entity : text.entities) {
		const auto type = ToMarkType(entity.type());
		if (!type
			|| (*type == MarkType::Link && !GoodLink(entity.data()))) {
			continue;
		}
		const auto withData = (*type == MarkType::Link)
			|| (*type == MarkType::Pre)
			|| (*type == MarkType::Blockquote);
		result.marks.push_back(Mark{
			.type = *type,
			.offset = entity.offset(),
			.length = entity.length(),
			.data = !withData
				? QString()
				: (*type == MarkType::Pre)
				? entity.data().left(kMaxLanguageLength)
				: entity.data(),
		});
	}
	return result;
}

[[nodiscard]] TextWithEntities FromContent(RunesCodec::Content content) {
	auto result = TextWithEntities{ std::move(content.text) };
	for (const auto &mark : content.marks) {
		if (mark.type == MarkType::Link && !GoodLink(mark.data)) {
			continue;
		}
		result.entities.push_back(EntityInText(
			FromMarkType(mark.type),
			mark.offset,
			mark.length,
			mark.data));
	}
	// The server finds links in ordinary messages, here it can't.
	TextUtilities::ParseEntities(
		result,
		TextParseLinks | TextParseMentions | TextParseHashtags);
	return result;
}

[[nodiscard]] QByteArray KeyForSending(not_null<PeerData*> peer) {
	const auto keys = ChatKeys(peer);
	return keys.empty() ? QByteArray() : keys.front();
}

[[nodiscard]] TextWithEntities WithEntities(const TextWithTags &text) {
	return {
		text.text,
		TextUtilities::ConvertTextTagsToEntities(text.tags),
	};
}

[[nodiscard]] int CaptionLimit(not_null<PeerData*> peer) {
	return Data::PremiumLimits(&peer->session()).captionLengthCurrent();
}

// What was typed before the lock was closed is already on the server.
void ClearCloudDrafts(not_null<History*> history) {
	auto drafts = std::vector<std::pair<MsgId, PeerId>>();
	for (const auto &[key, draft] : history->draftsMap()) {
		if (key.isCloud()
			&& draft
			&& !draft->hasRichMessage()
			&& !draft->textWithTags.text.isEmpty()) {
			drafts.emplace_back(key.topicRootId(), key.monoforumPeerId());
		}
	}
	for (const auto &[topicRootId, monoforumPeerId] : drafts) {
		history->clearCloudDraft(topicRootId, monoforumPeerId);

		using Flag = MTPmessages_SaveDraft::Flag;
		const auto inThread = topicRootId || monoforumPeerId;
		history->session().api().request(MTPmessages_SaveDraft(
			MTP_flags(inThread ? Flag::f_reply_to : Flag()),
			Data::ReplyToForMTP(history, FullReplyTo{
				.topicRootId = topicRootId,
				.monoforumPeerId = monoforumPeerId,
			}),
			history->peer->input(),
			MTP_string(),
			MTPVector<MTPMessageEntity>(),
			MTPInputMedia(),
			MTP_long(0), // effect
			MTPSuggestedPost(),
			MTPInputRichMessage()
		)).send();
	}
}

void SetRunesOn(not_null<PeerData*> peer, bool on) {
	SetPeerInList(&peer->session(), ListName(), peer->id, on);
	if (on) {
		if (const auto history = peer->owner().historyLoaded(peer)) {
			ClearCloudDrafts(history);
		}
	}
}

void SaveSecretWord(not_null<PeerData*> peer, const QByteArray &key) {
	const auto session = &peer->session();
	auto keys = ChatKeys(peer);
	keys.erase(ranges::remove(keys, key), end(keys));
	keys.insert(begin(keys), key);
	if (keys.size() > kMaxWords) {
		keys.resize(kMaxWords);
	}
	SetText(session, KeysName(), PeerKey(peer), SerializeKeys(keys));
	ReadSecretMessagesAgain(session);
}

void RemoveSecretWord(not_null<PeerData*> peer) {
	const auto session = &peer->session();
	SetText(session, KeysName(), PeerKey(peer), QString());
	if (const auto from = peer->migrateFrom()) {
		SetText(session, KeysName(), PeerKey(from), QString());
	}
	ReadSecretMessagesAgain(session);
}

void SecretWordBox(
		not_null<Ui::GenericBox*> box,
		not_null<PeerData*> peer) {
	const auto has = HasSecretWord(peer);
	box->setTitle(rpl::single(Tr("Secret word", "Секретное слово")));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(has
			? Tr("New word or phrase", "Новое слово или фраза")
			: Tr("Word or phrase", "Слово или фраза"))));
	Ui::AddSkip(box->verticalLayout());
	Ui::AddDividerText(box->verticalLayout(), rpl::single(Tr(
		"Enter the same word on both sides, once. Tell it in person: "
		"without it even Zengram shows only runes. "
		"A phrase of a few words is harder to guess.",
		"Введите одно и то же слово с обеих сторон, один раз. "
		"Передайте его лично: без него даже Zengram покажет только руны. "
		"Фразу из нескольких слов подобрать труднее.")));
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	const auto save = [=] {
		const auto key = RunesCodec::KeyFromWord(
			field->getLastText(),
			ChatSalt(peer));
		if (key.isEmpty()) {
			field->showError();
			return;
		}
		const auto show = box->uiShow();
		SaveSecretWord(peer, key);
		if (RunesAvailable(peer) && Enabled(Option::Runes)) {
			SetRunesOn(peer, true);
		}
		box->closeBox();
		show->showToast(Tr(
			"The secret word is set.",
			"Секретное слово задано."));
	};
	field->submits(
	) | rpl::on_next([=] { save(); }, field->lifetime());
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	if (has) {
		box->addLeftButton(
			rpl::single(Tr("Forget the word", "Забыть слово")),
			[=] {
				RemoveSecretWord(peer);
				box->closeBox();
			});
	}
}

// All lines open together, each next one a little later.
[[nodiscard]] int RevealedWidth(
		const std::vector<Ui::Text::LineLayoutInfo> &lines,
		int index,
		float64 progress) {
	const auto count = int(lines.size());
	const auto delay = (count > 1) ? (0.4 * index / (count - 1)) : 0.;
	const auto local = std::clamp((progress - delay) / 0.6, 0., 1.);
	return int(base::SafeRound(lines[index].width * local));
}

} // namespace

bool RunesAvailable(not_null<PeerData*> peer) {
	const auto user = peer->asUser();
	return !peer->isServiceUser()
		&& !peer->isRepliesChat()
		&& !peer->isVerifyCodes()
		&& !peer->isMonoforum()
		&& (!user || !user->isBot());
}

bool RunesOn(not_null<PeerData*> peer) {
	return Enabled(Option::Runes)
		&& PeerInList(&peer->session(), ListName(), peer->id)
		&& RunesAvailable(peer);
}

rpl::producer<bool> RunesOnValue(not_null<PeerData*> peer) {
	return rpl::combine(
		EnabledValue(Option::Runes),
		rpl::single(rpl::empty) | rpl::then(
			ListChanges(&peer->session(), ListName()))
	) | rpl::map([=] {
		return RunesOn(peer);
	}) | rpl::distinct_until_changed();
}

bool RunesForSending(
		not_null<PeerData*> peer,
		const Api::SendOptions &options) {
	return !options.shortcutId
		&& !options.welcomeTemplate
		&& RunesOn(peer);
}

bool RunesForEditing(not_null<const HistoryItem*> item) {
	return item->Has<HistoryMessageRunes>()
		|| (!item->isBusinessShortcut()
			&& !item->isWelcomeTemplate()
			&& RunesOn(item->history()->peer));
}

TextWithEntities ToRunes(
		not_null<PeerData*> peer,
		const TextWithEntities &text,
		int limit) {
	if (text.empty()) {
		return {};
	}
	const auto key = KeyForSending(peer);
	auto result = RunesCodec::Encode(ToContent(text), key);
	if (limit > 0 && result.size() > limit) {
		// Better without formatting than not sent at all.
		result = RunesCodec::Encode({ .text = text.text }, key);
	}
	return { result };
}

int RunesPartLimit(
		not_null<PeerData*> peer,
		const TextWithEntities &text,
		int limit) {
	const auto fits = [&](int length) {
		const auto part = (length < text.text.size())
			? Ui::Text::Mid(text, 0, length)
			: text;
		return ToRunes(peer, part).text.size() + kLengthMargin <= limit;
	};
	auto result = std::min(int(text.text.size()), limit);
	while (result > kMinPartLength && !fits(result)) {
		result = result * 3 / 4;
	}
	return std::max(result, kMinPartLength);
}

TextWithTags TakeLongRunesCaption(
		not_null<PeerData*> peer,
		const Api::SendOptions &options,
		TextWithTags &caption) {
	return (caption.text.isEmpty()
		|| !RunesForSending(peer, options)
		|| (ToRunes(peer, WithEntities(caption)).text.size() + kLengthMargin
			<= CaptionLimit(peer)))
		? TextWithTags()
		: base::take(caption);
}

void SendLongRunesCaptions(
		Api::SendAction action,
		std::vector<TextWithTags> captions) {
	const auto api = &action.history->session().api();
	action.clearDraft = false;
	action.options.starsApproved = 0; // Only the media was paid for.
	for (auto &caption : captions) {
		auto message = Api::MessageToSend(action);
		message.textWithTags = std::move(caption);
		api->sendMessage(std::move(message));
	}
}

TextWithEntities JoinRunesCaptions(
		not_null<const HistoryItem*> first,
		not_null<const HistoryItem*> second) {
	const auto peer = first->history()->peer;
	auto joined = first->readableText();
	joined.append('\n').append(second->readableText());
	return ToRunes(peer, joined, CaptionLimit(peer));
}

bool RunesEditTooLong(
		not_null<const HistoryItem*> item,
		const TextWithTags &text) {
	return RunesEditTooLong(item, WithEntities(text));
}

bool RunesEditTooLong(
		not_null<const HistoryItem*> item,
		const TextWithEntities &text) {
	if (!RunesForEditing(item)) {
		return false;
	}
	const auto peer = item->history()->peer;
	const auto limits = Data::PremiumLimits(&peer->session());
	const auto media = item->media();
	const auto limit = (media && media->allowsEditCaption())
		? limits.captionLengthCurrent()
		: limits.messageLengthCurrent();
	return ToRunes(peer, text).text.size() + kLengthMargin > limit;
}

void ShowRunesTooLong() {
	Ui::Toast::Show(Tr(
		"This text is too long in runes. Please shorten it.",
		"Рунами этот текст не помещается. Сократите его."));
}

void ShowRunesNoRich() {
	Ui::Toast::Show(Tr(
		"This message can't be written in runes. Open the lock to edit it.",
		"Такое сообщение рунами не записать. Откройте замок, чтобы изменить его."));
}

bool RunesFound(const QString &text) {
	return RunesCodec::DetectKind(text) != Kind::None;
}

bool ReadRunes(
		not_null<HistoryItem*> item,
		const QString &text,
		HistoryMessageRunes &to) {
	const auto kind = RunesCodec::DetectKind(text);
	if (kind == Kind::None) {
		return false;
	}
	const auto secret = (kind == Kind::Secret);
	const auto peer = item->history()->peer;
	auto content = RunesCodec::Decode(
		text,
		secret ? KeysForReading(peer) : std::vector<QByteArray>());
	if (!content && !secret) {
		return false; // Someone just writes in runes.
	}
	if (secret) {
		SecretMessages(&peer->session()).emplace(item->fullId());
	}
	auto readable = content
		? FromContent(std::move(*content))
		: TextWithEntities();
	if (to.text != readable) {
		to.revealed = false;
		to.reveal.stop();
	}
	to.text = std::move(readable);
	to.locked = to.text.empty();
	return true;
}

float64 RunesRevealProgress(not_null<HistoryItem*> item) {
	const auto runes = item->Get<HistoryMessageRunes>();
	if (!runes || runes->locked) {
		return 1.;
	} else if (!runes->revealed) {
		runes->revealed = true;
		if (!item->isSending() && !anim::Disabled()) {
			const auto owner = &item->history()->owner();
			const auto raw = item.get();
			runes->reveal.start([=] {
				owner->requestItemRepaint(raw);
			}, 0., 1., kRevealDuration);
		}
	}
	return runes->reveal.value(1.);
}

QRegion RunesRevealedRegion(
		const std::vector<Ui::Text::LineLayoutInfo> &lines,
		QPoint position,
		float64 progress) {
	auto result = QRegion();
	auto top = 0;
	for (auto i = 0; i != int(lines.size()); ++i) {
		const auto &line = lines[i];
		const auto width = RevealedWidth(lines, i, progress);
		const auto left = line.rtl
			? (line.left + line.width - width)
			: line.left;
		result += QRect(left, top, width, line.bottom - top);
		top = line.bottom;
	}
	return result.translated(position);
}

void PaintRunesReveal(
		QPainter &p,
		const std::vector<Ui::Text::LineLayoutInfo> &lines,
		QPoint position,
		const QString &runes,
		float64 progress) {
	if (runes.isEmpty()) {
		return;
	}
	const auto &font = st::msgFont;
	const auto opacity = p.opacity();
	p.setFont(font);
	p.setOpacity(opacity * 0.7);
	auto from = 0;
	auto top = 0;
	for (auto i = 0; i != int(lines.size()); ++i) {
		const auto &line = lines[i];
		const auto width = RevealedWidth(lines, i, progress);
		const auto rect = QRect(
			line.left + (line.rtl ? 0 : width),
			top,
			line.width - width,
			line.bottom - top).translated(position);
		top = line.bottom;
		if (rect.isEmpty()) {
			continue;
		}
		// Enough runes to fill the line, the rest is clipped.
		const auto count = line.width / std::max(font->spacew, 1) + 1;
		auto part = runes.mid(from, count);
		while (part.size() < count) {
			part += runes;
		}
		from = (from + count) % runes.size();

		p.save();
		p.setClipRect(rect, Qt::IntersectClip);
		p.drawText(
			position.x() + line.left,
			position.y() + line.baseline,
			part.left(count));
		p.restore();
	}
	p.setOpacity(opacity);
}

QString RunesMark(not_null<const HistoryItem*> item) {
	const auto runes = item->Get<HistoryMessageRunes>();
	return !runes
		? QString()
		: runes->locked
		? Tr("needs the secret word ", "нужно секретное слово ")
		: (QString(QChar(0x16C9)) + ' ');
}

void AddRunesActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		std::shared_ptr<Ui::Show> show) {
	const auto runes = item->Get<HistoryMessageRunes>();
	if (!runes) {
		return;
	}
	if (runes->locked) {
		const auto peer = item->history()->peer;
		menu->addAction(
			Tr("Enter the secret word", "Ввести секретное слово"),
			[=] { show->showBox(Box(SecretWordBox, peer)); },
			&st::menuIconLock);
	}
	if (item->history()->peer->allowsForwarding()
		&& !item->forbidsForward()) {
		menu->addAction(
			Tr("Copy as runes", "Скопировать рунами"),
			[text = item->originalText().text] {
				QGuiApplication::clipboard()->setText(text);
			},
			&st::menuIconCopy);
	}
}

RunesLock::RunesLock(
	QWidget *parent,
	std::shared_ptr<Ui::Show> show,
	not_null<PeerData*> peer)
: RippleButton(parent, st::historySilentToggle.ripple)
, _show(std::move(show))
, _peer(peer)
, _on(RunesOn(peer))
, _secret(HasSecretWord(peer)) {
	resize(st::historySilentToggle.width, st::historySilentToggle.height);
	setMouseTracking(true);
	setAccessibleName(Tr("Send in runes", "Отправлять рунами"));

	setClickedCallback([=] { toggle(); });

	RunesOnValue(_peer) | rpl::on_next([=](bool on) {
		if (_on != on) {
			_on = on;
			_closing.start(
				[=] { update(); },
				on ? 0. : 1.,
				on ? 1. : 0.,
				kLockDuration);
			accessibilityStateChanged({ .checked = true });
		}
	}, lifetime());

	ListChanges(
		&_peer->session(),
		KeysName()
	) | rpl::on_next([=] {
		_secret = HasSecretWord(_peer);
		update();
	}, lifetime());
}

void RunesLock::toggle() {
	Ui::Tooltip::Hide();
	const auto on = !RunesOn(_peer);
	SetRunesOn(_peer, on);
	_show->showToast(!on
		? Tr("Messages go as usual.", "Сообщения уходят как обычно.")
		: _secret
		? Tr(
			"Messages go in runes with your secret word.",
			"Сообщения уходят рунами с секретным словом.")
		: Tr(
			"Messages go in runes. Only Zengram can read them.",
			"Сообщения уходят рунами. Прочитать их можно только в Zengram."));
}

void RunesLock::contextMenuEvent(QContextMenuEvent *e) {
	Ui::Tooltip::Hide();
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);
	const auto show = _show;
	const auto peer = _peer;
	_menu->addAction(
		(_secret
			? Tr("Change the secret word", "Сменить секретное слово")
			: Tr("Set a secret word", "Задать секретное слово")),
		[=] { show->showBox(Box(SecretWordBox, peer)); },
		&st::menuIconLock);
	if (_secret) {
		_menu->addAction(
			Tr("Forget the word", "Забыть слово"),
			[=] { RemoveSecretWord(peer); },
			&st::menuIconDelete);
	}
	_menu->popup(e->globalPos());
	e->accept();
}

void RunesLock::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	paintRipple(p, st::historySilentToggle.rippleAreaPosition, nullptr);

	const auto closed = _closing.value(_on ? 1. : 0.);
	const auto unit = style::ConvertScale(100) / 100.;
	const auto idle = isOver()
		? st::historyComposeIconFgOver->c
		: st::historyComposeIconFg->c;
	const auto color = anim::color(idle, st::windowActiveTextFg->c, closed);

	auto hq = PainterHighQualityEnabler(p);
	auto pen = QPen(color, 1.6 * unit);
	pen.setCapStyle(Qt::RoundCap);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	p.translate(QRectF(rect()).center());
	p.scale(unit, unit);
	pen.setWidthF(1.6);
	p.setPen(pen);

	const auto lift = 2.5 * (1. - closed);
	auto shackle = QPainterPath();
	shackle.moveTo(-3.5, -1.);
	shackle.lineTo(-3.5, -4. - lift);
	shackle.arcTo(QRectF(-3.5, -7.5 - lift, 7., 7.), 180., -180.);
	shackle.lineTo(3.5, -4. + 3. * closed - lift);
	p.drawPath(shackle);

	p.drawRoundedRect(QRectF(-6., -1., 12., 9.), 2., 2.);
	if (_secret) {
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawEllipse(QPointF(0., 3.5), 1.6, 1.6);
	}
}

void RunesLock::mouseMoveEvent(QMouseEvent *e) {
	RippleButton::mouseMoveEvent(e);
	if (rect().contains(e->pos())) {
		Ui::Tooltip::Show(1000, this);
	} else {
		Ui::Tooltip::Hide();
	}
}

void RunesLock::leaveEventHook(QEvent *e) {
	RippleButton::leaveEventHook(e);
	Ui::Tooltip::Hide();
}

QString RunesLock::tooltipText() const {
	return _on
		? Tr("Runes are on", "Руны включены")
		: Tr("Send in runes", "Отправлять рунами");
}

QPoint RunesLock::tooltipPos() const {
	return QCursor::pos();
}

bool RunesLock::tooltipWindowActive() const {
	return Ui::AppInFocus() && Ui::InFocusChain(window());
}

QAccessible::Role RunesLock::accessibilityRole() {
	return QAccessible::Role::CheckBox;
}

Ui::AccessibilityState RunesLock::accessibilityState() const {
	return { .checkable = true, .checked = _on };
}

QPoint RunesLock::prepareRippleStartPosition() const {
	const auto &st = st::historySilentToggle;
	const auto result = mapFromGlobal(QCursor::pos()) - st.rippleAreaPosition;
	const auto rect = QRect(0, 0, st.rippleAreaSize, st.rippleAreaSize);
	return rect.contains(result)
		? result
		: DisabledRippleStartPosition();
}

QImage RunesLock::prepareRippleMask() const {
	const auto size = st::historySilentToggle.rippleAreaSize;
	return Ui::RippleAnimation::EllipseMask(QSize(size, size));
}

} // namespace Zengram
