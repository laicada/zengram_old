/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_voice_part.h"

#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_instance.h"
#include "storage/storage_account.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/text/format_values.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "zengram/zengram_settings.h"
#include "styles/style_basic.h"
#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Zengram {
namespace {

constexpr auto kDefaultLength = TimeId(5);
constexpr auto kMinDuration = TimeId(2);
constexpr auto kLinkStart = "internal:media_timestamp?base=doc";

struct Playing {
	DocumentData *document = nullptr;
	FullMsgId itemId;
	rpl::lifetime lifetime;
	int generation = 0;
};

[[nodiscard]] Playing &Current() {
	static auto result = Playing();
	return result;
}

void Forget() {
	auto &current = Current();
	++current.generation;
	current.document = nullptr;
	current.itemId = FullMsgId();
	current.lifetime.destroy();
}

[[nodiscard]] TimeId Seconds(not_null<DocumentData*> document) {
	return TimeId(std::max(document->duration(), crl::time(0)) / 1000);
}

[[nodiscard]] bool IsCurrent(
		const ::Media::Player::TrackState &state,
		not_null<DocumentData*> document,
		FullMsgId itemId) {
	return (state.id.audio() == document)
		&& (state.id.contextId() == itemId);
}

void StopVoicePart(FullMsgId itemId) {
	if (Current().document && Current().itemId == itemId) {
		Forget();
		::Media::Player::instance()->stop(AudioMsgId::Type::Voice);
	}
}

// Two handles over the waveform, moving by whole seconds.
class PartSelector final : public Ui::RpWidget {
public:
	PartSelector(
		QWidget *parent,
		not_null<DocumentData*> document,
		VoicePart part);

	[[nodiscard]] VoicePart value() const {
		return _part.current();
	}
	[[nodiscard]] rpl::producer<VoicePart> partValue() const {
		return _part.value();
	}
	[[nodiscard]] rpl::producer<> dragStarts() const {
		return _dragStarts.events();
	}
	void setPosition(float64 progress); // Less than zero hides it.

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;

private:
	enum class Drag {
		None,
		From,
		Till,
	};

	[[nodiscard]] QRect inner() const;
	[[nodiscard]] float64 toX(TimeId time) const;
	[[nodiscard]] TimeId toTime(int x) const;
	[[nodiscard]] Drag closest(int x) const;
	void drag(int x);

	const crl::time _duration = 0;
	const TimeId _seconds = 0;
	std::vector<float64> _bars;
	rpl::variable<VoicePart> _part;
	rpl::event_stream<> _dragStarts;
	Drag _drag = Drag::None;
	float64 _position = -1.;

};

[[nodiscard]] bool operator==(VoicePart a, VoicePart b) {
	return (a.from == b.from) && (a.till == b.till);
}

[[nodiscard]] std::vector<float64> CollectBars(
		not_null<DocumentData*> document) {
	const auto voice = document->voice();
	if (!voice || voice->waveform.isEmpty() || voice->waveform[0] < 0) {
		return {};
	}
	const auto max = std::max(int(voice->wavemax), 1);
	auto result = std::vector<float64>();
	result.reserve(voice->waveform.size());
	for (const auto value : voice->waveform) {
		result.push_back(std::clamp(value / float64(max), 0., 1.));
	}
	return result;
}

PartSelector::PartSelector(
	QWidget *parent,
	not_null<DocumentData*> document,
	VoicePart part)
: RpWidget(parent)
, _duration(std::max(document->duration(), crl::time(1000)))
, _seconds(Seconds(document))
, _bars(CollectBars(document))
, _part(part) {
	setMouseTracking(true);
}

void PartSelector::setPosition(float64 progress) {
	if (_position != progress) {
		_position = progress;
		update();
	}
}

int PartSelector::resizeGetHeight(int newWidth) {
	return st::msgWaveformMax * 3;
}

QRect PartSelector::inner() const {
	// Half of a handle sticks out on both sides.
	const auto skip = st::msgWaveformBar * 3;
	return rect().marginsRemoved({ skip, 0, skip, 0 });
}

float64 PartSelector::toX(TimeId time) const {
	const auto area = inner();
	const auto progress = (time >= _seconds)
		? 1. // The last part of a second belongs to the last second.
		: (time * 1000. / _duration);
	return area.x() + area.width() * progress;
}

TimeId PartSelector::toTime(int x) const {
	const auto area = inner();
	const auto progress = (x - area.x()) / float64(std::max(area.width(), 1));
	return std::clamp(
		TimeId(base::SafeRound(progress * _duration / 1000.)),
		TimeId(0),
		_seconds);
}

PartSelector::Drag PartSelector::closest(int x) const {
	const auto part = _part.current();
	const auto from = toX(part.from);
	const auto till = toX(part.till);
	return (std::abs(x - from) < std::abs(x - till))
		? Drag::From
		: Drag::Till;
}

void PartSelector::drag(int x) {
	auto part = _part.current();
	const auto time = toTime(x);
	if (_drag == Drag::From) {
		part.from = std::min(time, part.till - 1);
	} else if (_drag == Drag::Till) {
		part.till = std::max(time, part.from + 1);
	}
	_part = part;
	update();
}

void PartSelector::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	_drag = closest(e->pos().x());
	_dragStarts.fire({});
	drag(e->pos().x());
}

void PartSelector::mouseMoveEvent(QMouseEvent *e) {
	setCursor(style::cur_sizehor);
	if (_drag != Drag::None) {
		drag(e->pos().x());
	}
}

void PartSelector::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		_drag = Drag::None;
	}
}

void PartSelector::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);

	const auto area = inner();
	const auto part = _part.current();
	const auto from = toX(part.from);
	const auto till = toX(part.till);
	const auto radius = st::roundRadiusSmall;

	auto selected = st::windowBgActive->c;
	selected.setAlphaF(selected.alphaF() * 0.12);
	p.setBrush(selected);
	p.drawRoundedRect(
		QRectF(from, 0, till - from, height()),
		radius,
		radius);

	const auto step = st::msgWaveformBar + st::msgWaveformSkip;
	const auto count = std::max(area.width() / step, 1);
	const auto middle = height() / 2.;
	const auto max = height() - 2. * st::msgWaveformBar;
	for (auto i = 0; i != count; ++i) {
		auto value = 0.;
		if (const auto size = int(_bars.size())) {
			const auto begin = i * size / count;
			const auto end = std::max((i + 1) * size / count, begin + 1);
			for (auto j = begin; j != std::min(end, size); ++j) {
				value = std::max(value, _bars[j]);
			}
		}
		const auto left = area.x() + i * step;
		const auto center = left + st::msgWaveformBar / 2.;
		const auto barHeight = st::msgWaveformMin
			+ value * (max - st::msgWaveformMin);
		p.setBrush((center >= from && center <= till)
			? st::msgWaveformInActive
			: st::msgWaveformInInactive);
		p.drawRect(QRectF(
			left,
			middle - barHeight / 2.,
			st::msgWaveformBar,
			barHeight));
	}

	if (_position >= 0.) {
		p.setBrush(st::windowFg);
		p.drawRect(QRectF(
			area.x() + area.width() * std::min(_position, 1.),
			0,
			st::lineWidth,
			height()));
	}

	p.setBrush(st::windowBgActive);
	const auto width = st::msgWaveformBar * 2.;
	for (const auto x : { from, till }) {
		p.drawRoundedRect(
			QRectF(x - width / 2., 0, width, height()),
			width / 2.,
			width / 2.);
	}
}

[[nodiscard]] VoicePart StartingPart(
		not_null<DocumentData*> document,
		FullMsgId itemId) {
	const auto seconds = Seconds(document);
	const auto state = ::Media::Player::instance()->getState(
		AudioMsgId::Type::Voice);
	auto from = TimeId(0);
	if (IsCurrent(state, document, itemId)
		&& !::Media::Player::IsStoppedOrStopping(state.state)
		&& state.frequency > 0
		&& state.position > 0) {
		from = TimeId(state.position / state.frequency);
	}
	from = std::clamp(from, TimeId(0), seconds - 1);
	return { from, std::min(from + kDefaultLength, seconds) };
}

void VoicePartBox(
		not_null<Ui::GenericBox*> box,
		not_null<DocumentData*> document,
		FullMsgId itemId,
		Fn<void(QString)> reply) {
	box->setTitle(rpl::single(Tr("Reply to a part", "Ответить на кусок")));

	const auto selector = box->addRow(object_ptr<PartSelector>(
		box,
		document,
		StartingPart(document, itemId)));
	box->addRow(
		object_ptr<Ui::FlatLabel>(
			box,
			selector->partValue() | rpl::map(VoicePartText),
			st::boxLabel),
		st::boxRowPadding + QMargins(0, st::boxLittleSkip, 0, 0));

	const auto listening = box->lifetime().make_state<
		rpl::variable<bool>>(false);
	const auto stop = [=] {
		StopVoicePart(itemId);
		*listening = false;
		selector->setPosition(-1.);
	};
	selector->dragStarts() | rpl::on_next(stop, box->lifetime());

	::Media::Player::instance()->updatedNotifier(
	) | rpl::filter([=](const ::Media::Player::TrackState &state) {
		return listening->current() && IsCurrent(state, document, itemId);
	}) | rpl::on_next([=](const ::Media::Player::TrackState &state) {
		if (::Media::Player::IsStoppedOrStopping(state.state)) {
			*listening = false;
			selector->setPosition(-1.);
		} else if (state.position >= 0 && state.frequency > 0) {
			selector->setPosition(state.position * 1000.
				/ state.frequency
				/ std::max(document->duration(), crl::time(1)));
		}
	}, box->lifetime());

	// If something else starts playing we get no updates about our message.
	::Media::Player::instance()->startsPlay(
		AudioMsgId::Type::Voice
	) | rpl::on_next([=] {
		const auto state = ::Media::Player::instance()->getState(
			AudioMsgId::Type::Voice);
		if (!IsCurrent(state, document, itemId)) {
			*listening = false;
			selector->setPosition(-1.);
		}
	}, box->lifetime());

	box->boxClosing() | rpl::on_next(stop, box->lifetime());

	box->addButton(rpl::single(Tr("Reply", "Ответить")), [=] {
		const auto text = VoicePartText(selector->value());
		const auto callback = reply;
		box->closeBox();
		callback(text);
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	box->addLeftButton(listening->value() | rpl::map([](bool playing) {
		return playing ? Tr("Stop", "Стоп") : Tr("Listen", "Послушать");
	}), [=] {
		if (listening->current()) {
			stop();
		} else {
			PlayVoicePart(document, itemId, selector->value());
			*listening = true;
		}
	});
}

} // namespace

QString VoicePartText(VoicePart part) {
	// Without spaces around the dash the times are not links in Telegram.
	return Ui::FormatDurationText(part.from)
		+ u" \u2013 "_q
		+ Ui::FormatDurationText(part.till);
}

void PlayVoicePart(
		not_null<DocumentData*> document,
		FullMsgId itemId,
		VoicePart part) {
	const auto player = ::Media::Player::instance();
	auto &local = document->session().local();
	const auto remembered = local.mediaLastPlaybackPosition(document->id);

	Forget();
	local.setMediaLastPlaybackPosition(
		document->id,
		part.from * crl::time(1000));
	player->play({ document, itemId });

	auto &current = Current();
	const auto generation = current.generation;
	current.document = document;
	current.itemId = itemId;

	const auto toEnd = (part.till >= Seconds(document));

	// The player can't be stopped from inside of its own notification.
	const auto finish = [=](bool stop) {
		crl::on_main(&document->session(), [=] {
			if (Current().generation != generation) {
				return;
			}
			Forget();
			if (stop) {
				player->stop(AudioMsgId::Type::Voice);
				document->session().local().setMediaLastPlaybackPosition(
					document->id,
					remembered);
			}
		});
	};
	player->updatedNotifier(
	) | rpl::filter([](const ::Media::Player::TrackState &state) {
		return (state.id.type() == AudioMsgId::Type::Voice);
	}) | rpl::on_next([=](const ::Media::Player::TrackState &state) {
		if (!IsCurrent(state, document, itemId)
			|| ::Media::Player::IsStopped(state.state)) {
			finish(false);
		} else if (!toEnd
			&& state.frequency > 0
			&& state.position >= int64(part.till) * state.frequency) {
			finish(true);
		}
	}, current.lifetime);

	// Playing again or seeking by hand means "not only this part".
	rpl::merge(
		player->startsPlay(AudioMsgId::Type::Voice),
		player->seekingChanges(AudioMsgId::Type::Voice) | rpl::to_empty
	) | rpl::on_next([=] {
		finish(false);
	}, current.lifetime);
}

bool VoicePartPlaying(const AudioMsgId &id) {
	const auto &current = Current();
	return current.document
		&& (id.audio() == current.document)
		&& (id.contextId() == current.itemId);
}

TextWithEntities JoinVoicePartLinks(
		TextWithEntities text,
		not_null<DocumentData*> document) {
	if (!document->isVoiceMessage()) {
		return text;
	}
	const auto start = QString::fromLatin1(kLinkStart);
	const auto time = [&](const EntityInText &entity) {
		if (entity.type() != EntityType::CustomUrl
			|| !entity.data().startsWith(start)) {
			return TimeId(-1);
		}
		const auto data = entity.data();
		const auto index = data.lastIndexOf(u"&t="_q);
		auto ok = false;
		const auto result = data.mid(index + 3).toInt(&ok);
		return (index > 0 && ok) ? TimeId(result) : TimeId(-1);
	};
	auto &entities = text.entities;
	for (auto i = 0; i + 1 < entities.size(); ++i) {
		const auto &first = entities[i];
		const auto &second = entities[i + 1];
		const auto from = time(first);
		const auto till = time(second);
		if (from < 0 || till <= from) {
			continue;
		}
		const auto end = first.offset() + first.length();
		const auto between = base::StringViewMid(
			text.text,
			end,
			second.offset() - end).trimmed();
		if (between != u"-"_q
			&& between != u"\u2013"_q
			&& between != u"\u2014"_q) {
			continue;
		}
		const auto joined = EntityInText(
			EntityType::CustomUrl,
			first.offset(),
			second.offset() + second.length() - first.offset(),
			first.data() + u"&till="_q + QString::number(till));
		entities[i] = joined;
		entities.removeAt(i + 1);
	}
	return text;
}

void AddVoicePartAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		std::shared_ptr<Ui::Show> show,
		Fn<void(QString)> reply) {
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	if (!Enabled(Option::VoiceParts)
		|| !document
		|| !document->isVoiceMessage()
		|| media->ttlSeconds()
		|| Seconds(document) < kMinDuration) {
		return;
	}
	const auto itemId = item->fullId();
	menu->addAction(Tr("Reply to a part", "Ответить на кусок"), [=] {
		show->showBox(Box(VoicePartBox, document, itemId, reply));
	}, &st::menuIconReply);
}

} // namespace Zengram
