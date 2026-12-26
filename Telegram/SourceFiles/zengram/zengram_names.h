/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "ui/text/text_entity.h"

class PeerData;
class UserData;

namespace Main {
class Session;
} // namespace Main

namespace Zengram {

// Streamer mode shows runes instead of the names of people. The runes of one
// person are always the same on this computer, but they say nothing about
// the name, not even its length.
//
// PeerData::name() and shortName() already return the runes. Use realName()
// and realShortName() where the name is saved, sent, sorted or searched by.
// PeerData::username() stays real, because links are made of it: show people
// ShownUsername() instead.

// Groups, channels, bots and service accounts keep their names.
[[nodiscard]] bool NameHidden(not_null<const PeerData*> peer);

[[nodiscard]] const QString &RuneName(not_null<const PeerData*> peer);
[[nodiscard]] const QString &RuneShortName(not_null<const PeerData*> peer);

[[nodiscard]] QString ShownUsername(not_null<const PeerData*> peer);
[[nodiscard]] QString ShownUsername(
	not_null<const PeerData*> peer,
	const QString &username);

// The same for "@username".
[[nodiscard]] QString ShownMention(
	not_null<const PeerData*> peer,
	const QString &mention);

// For people known only by a name: hidden senders, signatures, contacts.
[[nodiscard]] QString ShownName(const QString &name);

// Names inside of a message. The length does not change, so that quotes,
// search highlighting and other offsets in the text stay right. A mention
// of someone unknown can be a channel, so it is left as is in posts.
[[nodiscard]] TextWithEntities WithShownMentions(
	not_null<Main::Session*> session,
	TextWithEntities text,
	bool post);

// Service messages keep the text that was made when they were loaded, maybe
// before the mode was switched. This puts the right names in the links and
// hides mentions.
[[nodiscard]] TextWithEntities WithShownNames(
	not_null<Main::Session*> session,
	TextWithEntities text,
	const std::vector<ClickHandlerPtr> &links);

// Everything that shows names has to be updated when the mode is switched.
void RefreshShownNames();

} // namespace Zengram
