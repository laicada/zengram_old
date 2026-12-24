/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_links.h"

#include "chat_helpers/message_field.h" // ConvertTextTagsToEntities.
#include "ui/text/text_entity.h"
#include "ui/widgets/fields/input_field.h"
#include "zengram/zengram_settings.h"

namespace Zengram {
namespace {

struct Range {
	int from = 0;
	int till = 0;
};
using Ranges = std::vector<Range>; // Sorted, without intersections.

struct HostRule {
	const char *host;
	std::vector<const char*> names;
};

[[nodiscard]] bool IsTrackingEverywhere(const QString &name) {
	static const auto kPrefixes = std::array{
		u"utm_"_q,
		u"mtm_"_q,
		u"matomo_"_q,
		u"hsa_"_q,
	};
	static const auto kNames = base::flat_set<QString>{
		u"fbclid"_q,
		u"gclid"_q,
		u"gclsrc"_q,
		u"dclid"_q,
		u"gbraid"_q,
		u"wbraid"_q,
		u"gad_source"_q,
		u"gad_campaignid"_q,
		u"srsltid"_q,
		u"_ga"_q,
		u"_gl"_q,
		u"msclkid"_q,
		u"twclid"_q,
		u"ttclid"_q,
		u"yclid"_q,
		u"ysclid"_q,
		u"ymclid"_q,
		u"_openstat"_q,
		u"igsh"_q,
		u"igshid"_q,
		u"mibextid"_q,
		u"mc_cid"_q,
		u"mc_eid"_q,
		u"mkt_tok"_q,
		u"_hsenc"_q,
		u"_hsmi"_q,
		u"__hstc"_q,
		u"__hssc"_q,
		u"__hsfp"_q,
		u"vero_id"_q,
		u"oly_anon_id"_q,
		u"oly_enc_id"_q,
		u"rb_clickid"_q,
	};
	return kNames.contains(name)
		|| ranges::any_of(kPrefixes, [&](const QString &prefix) {
			return name.startsWith(prefix);
		});
}

// Short names mean something else on other sites, so they need a host.
[[nodiscard]] bool IsTrackingOnHost(
		const QString &host,
		const QString &name) {
	static const auto kRules = std::vector<HostRule>{
		{ "youtube.com", { "si", "pp", "feature", "ab_channel" } },
		{ "youtu.be", { "si", "pp", "feature" } },
		{ "spotify.com", { "si", "sp_cid" } },
		{ "soundcloud.com", { "si" } },
		{ "twitter.com", { "s", "t", "ref_src", "ref_url" } },
		{ "x.com", { "s", "t", "ref_src", "ref_url" } },
		{ "tiktok.com", {
			"_t",
			"_r",
			"is_from_webapp",
			"sender_device",
			"web_id",
		} },
		{ "reddit.com", { "share_id", "ref", "ref_source", "rdt" } },
		{ "facebook.com", { "rdid", "share_url", "__tn__", "__cft__[0]" } },
		{ "linkedin.com", { "trk", "rcm", "trackingid" } },
		{ "aliexpress.com", { "spm", "scm", "pvid", "algo_pvid" } },
		{ "bilibili.com", { "spm_id_from", "share_source", "vd_source" } },
	};
	for (const auto &rule : kRules) {
		const auto domain = QString::fromLatin1(rule.host);
		if (host != domain && !host.endsWith('.' + domain)) {
			continue;
		}
		for (const auto known : rule.names) {
			if (name == QString::fromLatin1(known)) {
				return true;
			}
		}
	}
	return false;
}

[[nodiscard]] QString HostOf(const QString &url) {
	const auto scheme = url.indexOf(u"://"_q);
	const auto from = (scheme >= 0) ? (scheme + 3) : 0;
	auto till = from;
	while (till < url.size()
		&& url[till] != '/'
		&& url[till] != '?'
		&& url[till] != '#') {
		++till;
	}
	auto result = url.mid(from, till - from).toLower();
	result = result.mid(result.lastIndexOf('@') + 1);
	const auto port = result.indexOf(':');
	return (port >= 0) ? result.mid(0, port) : result;
}

// What to remove from this url.
[[nodiscard]] Ranges TrackingRanges(const QString &url) {
	const auto question = int(url.indexOf('?'));
	if (question < 0) {
		return {};
	}
	const auto hash = int(url.indexOf('#'));
	if (hash >= 0 && hash < question) {
		return {};
	}
	const auto end = (hash >= 0) ? hash : int(url.size());
	const auto host = HostOf(url);

	auto result = Ranges();
	auto hasKept = false;
	auto hasNotEmptyKept = false;
	for (auto from = question + 1; from <= end;) {
		const auto found = int(url.indexOf('&', from));
		const auto till = (found >= 0 && found < end) ? found : end;
		const auto name = url.mid(from, till - from).section(
			'=',
			0,
			0).toLower();
		if (IsTrackingEverywhere(name) || IsTrackingOnHost(host, name)) {
			// Together with one of the separators around.
			result.push_back(hasKept
				? Range{ from - 1, till }
				: Range{ from, std::min(till + 1, end) });
		} else {
			hasKept = true;
			hasNotEmptyKept = hasNotEmptyKept || (till > from);
		}
		from = till + 1;
	}
	if (!result.empty() && !hasNotEmptyKept) {
		return { Range{ question, end } };
	}
	return result;
}

[[nodiscard]] QString Remove(QString text, const Ranges &ranges) {
	for (const auto &range : ranges | ranges::views::reverse) {
		text.remove(range.from, range.till - range.from);
	}
	return text;
}

[[nodiscard]] QString Clean(const QString &url) {
	return Remove(url, TrackingRanges(url));
}

// Where this position goes after the removal.
[[nodiscard]] int Moved(int position, const Ranges &ranges) {
	auto result = position;
	for (const auto &range : ranges) {
		if (range.from >= position) {
			break;
		}
		result -= std::min(range.till, position) - range.from;
	}
	return result;
}

// What to remove from the links that are written in the text itself.
[[nodiscard]] Ranges TextRanges(const QString &text, const Ranges &skip) {
	auto result = Ranges();
	if (!text.contains('?')) {
		return result;
	}
	const auto parsed = TextUtilities::ParseEntities(text, TextParseLinks);
	for (const auto &entity : parsed.entities) {
		if (entity.type() != EntityType::Url) {
			continue;
		}
		const auto from = entity.offset();
		const auto till = from + entity.length();
		if (ranges::any_of(skip, [&](const Range &range) {
			return (range.from < till) && (range.till > from);
		})) {
			continue;
		}
		const auto url = text.mid(from, till - from);
		for (const auto &range : TrackingRanges(url)) {
			result.push_back({ from + range.from, from + range.till });
		}
	}
	return result;
}

void CleanEntities(TextWithEntities &text, const Ranges &ranges) {
	auto entities = EntitiesInText();
	entities.reserve(text.entities.size());
	for (const auto &entity : text.entities) {
		const auto from = Moved(entity.offset(), ranges);
		const auto till = Moved(entity.offset() + entity.length(), ranges);
		if (till > from) {
			entities.push_back(EntityInText(
				entity.type(),
				from,
				till - from,
				((entity.type() == EntityType::CustomUrl)
					? Clean(entity.data())
					: entity.data())));
		}
	}
	text.text = Remove(text.text, ranges);
	text.entities = std::move(entities);
}

[[nodiscard]] Ranges CodeRanges(const EntitiesInText &entities) {
	auto result = Ranges();
	for (const auto &entity : entities) {
		if (entity.type() == EntityType::Code
			|| entity.type() == EntityType::Pre) {
			const auto from = entity.offset();
			result.push_back({ from, from + entity.length() });
		}
	}
	return result;
}

[[nodiscard]] QString CleanTag(const QString &id) {
	auto cleaned = std::vector<QString>();
	for (const auto &tag : TextUtilities::SplitTags(id)) {
		cleaned.push_back(Ui::InputField::IsValidMarkdownLink(tag)
			? Clean(tag.toString())
			: tag.toString());
	}
	auto views = QList<QStringView>();
	for (const auto &tag : cleaned) {
		views.push_back(tag);
	}
	return TextUtilities::JoinTag(views);
}

} // namespace

QString CleanLink(const QString &url) {
	return Enabled(Option::CleanLinks) ? Clean(url) : url;
}

void CleanLinks(TextWithTags &text) {
	if (!Enabled(Option::CleanLinks)) {
		return;
	}
	const auto ranges = TextRanges(
		text.text,
		CodeRanges(TextUtilities::ConvertTextTagsToEntities(text.tags)));
	auto tags = TextWithTags::Tags();
	tags.reserve(text.tags.size());
	for (const auto &tag : text.tags) {
		const auto from = Moved(tag.offset, ranges);
		const auto till = Moved(tag.offset + tag.length, ranges);
		if (till > from) {
			tags.push_back({ from, till - from, CleanTag(tag.id) });
		}
	}
	text.text = Remove(text.text, ranges);
	text.tags = std::move(tags);
}

void CleanLinks(TextWithEntities &text) {
	if (Enabled(Option::CleanLinks)) {
		CleanEntities(
			text,
			TextRanges(text.text, CodeRanges(text.entities)));
	}
}

void CleanLinks(TextForMimeData &text) {
	if (!Enabled(Option::CleanLinks)) {
		return;
	}
	const auto ranges = TextRanges(
		text.rich.text,
		CodeRanges(text.rich.entities));
	for (auto &tag : text.tags) {
		const auto from = Moved(tag.offset, ranges);
		const auto till = Moved(tag.offset + tag.length, ranges);
		tag.offset = from;
		tag.length = till - from;
	}

	// The expanded text has hidden links as well: "text (https://...)".
	text.expanded = (text.expanded == text.rich.text)
		? Remove(text.expanded, ranges)
		: Remove(text.expanded, TextRanges(text.expanded, {}));
	CleanEntities(text.rich, ranges);
}

} // namespace Zengram
