<p align="center"><img src="zengram/logo.png" width="128" alt="Zengram"></p>

# Zengram

Zengram is an unofficial Telegram client for Windows, a fork of
[Telegram Desktop](https://github.com/telegramdesktop/tdesktop) **v7.5.3**.
It adds privacy, chat and media options, its own ZEN look and a theme editor.

It uses the Telegram API with its own `api_id`, and it is not affiliated with
Telegram. The source code is under GPLv3 with the OpenSSL exception, like
upstream: see [LICENSE](LICENSE) and [LEGAL](LEGAL).

## What differs from Telegram Desktop

- Name **Zengram** and an own icon instead of the Telegram logo
  (app icons, intro screen, QR login).
- Own app ids (installer AppId, Windows AppUserModelID, notification
  activator), so Zengram can be installed next to Telegram Desktop.
  Its data lives in `%APPDATA%\Zengram`.
- Auto-update from Telegram's servers is off
  (`DESKTOP_APP_DISABLE_AUTOUPDATE=ON`), and so are crash reports to Telegram
  (`DESKTOP_APP_DISABLE_CRASH_REPORTS=ON`). Zengram checks this repository's
  Releases for new versions instead.

## Zengram features

All options are in Settings → Zengram, and every one is off until you turn it
on. Time spent in Zengram today is at the bottom of that section.

- **Ghost mode:** don't send read receipts, always appear offline, don't send
  "typing...", view stories without marking them as viewed.
- **Deleted messages:** messages that others delete stay in the chat with the
  "deleted" mark.
- **Edit history:** previous versions of an edited message are in its context
  menu, under "Edit history".
- **Remind me:** in the message menu; the message goes to Saved Messages as a
  scheduled message, so Telegram reminds you on every device.
- **Hide a person in groups:** "Hide messages from …" in the message menu
  hides their messages and notifications in all groups, only for you. Undo it
  from their profile menu.
- **Name history:** when someone changes their name or username while
  Zengram runs, the change is saved; "Name history" in their menu shows it.
- **Online alerts:** "Alert when online" in a person's chat or profile menu.
- **Accounts:** up to 32 accounts, without Premium.
- **Undo send:** a sent message waits 5 seconds, with "Undo" in a toast.
- **Quiet hours:** pick chats with "Add to quiet hours" in their menu; their
  notifications are silent at the time set in Settings (23:00–08:00 at first).
- **Local pins:** "Pin locally" in a chat's menu keeps it on top of the list
  below the regular pinned chats, with no limit, only on this computer.
- **Forward without author** by default (the forward box can still turn
  names back on).
- **Copy without names and time:** copying several messages gives their text
  only.
- **IDs:** message ID in the message menu (click to copy), user and chat ID in
  profiles.
- **Hide the stories bar** above the chat list and **hide call buttons** in
  chats and profiles.
- **Keywords:** messages with words from your list are highlighted and
  notify you even in muted chats.
- **Chat menu:** "Send silently by default" for chosen chats, "Mute until I
  reply" (the chat is unmuted as soon as you write there), "Screenshot of an
  area" (drag a rectangle on the screen, it opens in the send box).
- **Send images without compression** by default.
- **ZEN look:** themes with a horizon line or waves behind the chat, snow and
  colored garlands in winter, and a theme editor for colors, bubbles and
  background.
- **Confirmations** before calls, stickers and voice messages.
- **Clean links:** tracking parameters are removed when links are copied or
  sent.
- **Details:** seconds in message times, exact numbers of views, reactions and
  subscribers, approximate registration date in profiles, chat and date in the
  names of saved files, "To the beginning" in the chat menu.
- **Other:** hide sponsored messages in channels, keep the window on top.

Deleted messages and edit history cover messages loaded while Zengram runs and
are kept until it quits. Some of these options go against the Telegram API
Terms of Service; use them at your own risk.

## Download

Get `Zengram-setup-x64-<version>.exe` (installer) or
`Zengram-portable-x64-<version>.zip` from
[Releases](../../releases), or from the artifacts of the latest
[Windows installer](../../actions/workflows/windows.yml) run.

## How it is built

[.github/workflows/windows.yml](.github/workflows/windows.yml) builds on
GitHub Actions; nothing has to be built by hand.

1. Job **Libraries** builds Qt, FFmpeg, WebRTC and the other dependencies with
   upstream's `Telegram/build/prepare/prepare.py` and caches them. The first
   build takes many hours: when a run is about to hit the time limit, it saves
   its progress and starts the next run itself.
2. Job **Zengram** compiles the Release build with the `api_id` and `api_hash`
   from the repository secrets `ZENGRAM_API_ID` and `ZENGRAM_API_HASH`, then
   packs the installer ([zengram/installer.iss](zengram/installer.iss)) and a
   portable zip.

A push to `main` gives artifacts; a tag `v*` also publishes a release.

## Updating from upstream

Zengram is based on the upstream release written in
[.github/upstream-version](.github/upstream-version) (submodules point at
upstream). [upstream-sync.yml](.github/workflows/upstream-sync.yml) brings in
new releases, see [docs/upstream.md](docs/upstream.md). Upstream's own README
is kept in [docs/README.upstream.md](docs/README.upstream.md).
