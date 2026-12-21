/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_updater.h"

#include "base/timer.h"
#include "core/application.h"
#include "ui/basic_click_handlers.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/widgets/labels.h"
#include "zengram/zengram_settings.h"
#include "zengram/zengram_version.h"

#include "styles/style_layers.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>
#include <QtCore/QVersionNumber>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

namespace Zengram::Updater {
namespace {

constexpr auto kFirstCheckDelay = crl::time(15 * 1000);
constexpr auto kCheckPeriod = crl::time(6 * 60 * 60 * 1000);
constexpr auto kMaxNotes = 2000;

const auto kLatestUrl
	= u"https://api.github.com/repos/laicada/zengram/releases/latest"_q;

struct Asset {
	QString name;
	QString url;
	QString sha256;
	int64 size = 0;
	QString page;
};

struct Data {
	Status status;
	rpl::event_stream<> changes;
	QNetworkAccessManager network;
	QPointer<QNetworkReply> reply;
	std::unique_ptr<QFile> file;
	std::unique_ptr<QCryptographicHash> hash;
	Asset asset;
	base::Timer timer;
	bool started = false;
};

[[nodiscard]] Data &Instance() {
	// Never destroyed: it may still own a request when the app quits.
	static const auto result = new Data();
	return *result;
}

void SetStatus(Status status) {
	auto &data = Instance();
	data.status = std::move(status);
	data.changes.fire({});
}

void Fail(const QString &error) {
	auto status = Instance().status;
	status.state = State::Failed;
	status.error = error;
	SetStatus(std::move(status));
}

[[nodiscard]] QNetworkRequest MakeRequest(const QString &url) {
	auto result = QNetworkRequest(QUrl(url));
	result.setRawHeader(
		"User-Agent",
		"Zengram/" + QByteArray(ZengramVersionStr));
	result.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	return result;
}

[[nodiscard]] QVersionNumber ParseVersion(QString text) {
	if (text.startsWith('v') || text.startsWith('V')) {
		text = text.mid(1);
	}
	return QVersionNumber::fromString(text);
}

[[nodiscard]] QString UpdatesFolder() {
	return QStandardPaths::writableLocation(QStandardPaths::TempLocation)
		+ u"/zengram-update"_q;
}

[[nodiscard]] QString NetworkError() {
	return Tr(
		"Could not reach GitHub.",
		"Не удалось связаться с GitHub.");
}

void Parse(const QByteArray &bytes) {
	const auto object = QJsonDocument::fromJson(bytes).object();
	const auto tag = object.value(u"tag_name"_q).toString();
	const auto latest = ParseVersion(tag);
	if (latest.isNull()) {
		Fail(NetworkError());
		return;
	}
	const auto suffix = Portable() ? u".zip"_q : u".exe"_q;
	const auto prefix = Portable()
		? u"Zengram-portable-x64-"_q
		: u"Zengram-setup-x64-"_q;
	auto asset = Asset();
	for (const auto &value : object.value(u"assets"_q).toArray()) {
		const auto entry = value.toObject();
		const auto name = entry.value(u"name"_q).toString();
		if (name.startsWith(prefix) && name.endsWith(suffix)) {
			asset.name = name;
			asset.url = entry.value(u"browser_download_url"_q).toString();
			asset.size = int64(entry.value(u"size"_q).toDouble());
			const auto digest = entry.value(u"digest"_q).toString();
			if (digest.startsWith(u"sha256:"_q)) {
				asset.sha256 = digest.mid(7).toLower();
			}
			break;
		}
	}
	asset.page = object.value(u"html_url"_q).toString();

	auto status = Status();
	const auto newer = QVersionNumber::compare(
		latest,
		ParseVersion(CurrentVersion())) > 0;
	if (!newer || asset.url.isEmpty()) {
		status.state = State::Latest;
		SetStatus(std::move(status));
		return;
	}
	Instance().asset = asset;
	status.state = State::Available;
	status.version = latest.toString();
	status.notes = object.value(u"body"_q).toString().trimmed();
	if (status.notes.size() > kMaxNotes) {
		status.notes = status.notes.mid(0, kMaxNotes) + QString::fromUtf8("…");
	}
	SetStatus(std::move(status));
}

void Fetch(bool manual) {
	auto &data = Instance();
	const auto state = data.status.state;
	if (state == State::Checking
		|| state == State::Downloading
		|| state == State::Installing) {
		return;
	}
	if (manual || state != State::Available) {
		auto status = data.status;
		status.state = State::Checking;
		status.error = QString();
		SetStatus(std::move(status));
	}
	auto request = MakeRequest(kLatestUrl);
	request.setRawHeader("Accept", "application/vnd.github+json");
	const auto reply = data.network.get(request);
	data.reply = reply;
	QObject::connect(reply, &QNetworkReply::finished, [=] {
		reply->deleteLater();
		const auto available = (Instance().status.state == State::Available);
		if (reply->error() != QNetworkReply::NoError) {
			if (!available) {
				Fail(NetworkError());
			}
			return;
		}
		Parse(reply->readAll());
	});
}

#ifdef Q_OS_WIN
[[nodiscard]] QString Quoted(const QString &path) {
	auto result = QDir::toNativeSeparators(path);
	return '\'' + result.replace('\'', u"''"_q) + '\'';
}

[[nodiscard]] bool LaunchInstall(const QString &path) {
	const auto folder = UpdatesFolder();
	const auto script = folder + u"/install.ps1"_q;
	const auto exeDir = cExeDir().endsWith('/')
		? cExeDir().mid(0, cExeDir().size() - 1)
		: cExeDir();
	auto lines = QStringList{
		u"$ErrorActionPreference = 'Continue'"_q,
		u"Start-Transcript -Path %1 -Force | Out-Null"_q.arg(
			Quoted(folder + u"/install.log"_q)),
		u"Wait-Process -Id %1 -ErrorAction SilentlyContinue"_q.arg(
			QCoreApplication::applicationPid()),
		u"Start-Sleep -Milliseconds 500"_q,
	};
	if (Portable()) {
		const auto unpacked = folder + u"/unpacked"_q;
		lines
			<< u"Remove-Item -Recurse -Force %1 -ErrorAction SilentlyContinue"_q
				.arg(Quoted(unpacked))
			<< u"Expand-Archive -Path %1 -DestinationPath %2 -Force"_q.arg(
				Quoted(path),
				Quoted(unpacked))
			<< u"robocopy %1 %2 /E /R:10 /W:1 /NFL /NDL /NJH /NJS | Out-Null"_q
				.arg(Quoted(unpacked), Quoted(exeDir))
			<< u"Start-Process -FilePath %1"_q.arg(
				Quoted(exeDir + u"/Zengram.exe"_q));
	} else {
		lines
			<< u"Start-Process -FilePath %1 -ArgumentList "
				"'/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART',"
				"'/CLOSEAPPLICATIONS' -Wait"_q.arg(Quoted(path))
			<< u"Start-Process -FilePath %1"_q.arg(
				Quoted(exeDir + u"/Zengram.exe"_q));
	}
	lines.append(u"Stop-Transcript | Out-Null"_q);

	auto file = QFile(script);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		return false;
	}
	// Windows PowerShell reads a script without a BOM in the ANSI codepage.
	file.write("\xEF\xBB\xBF");
	file.write(lines.join(u"\r\n"_q).toUtf8());
	file.close();

	return QProcess::startDetached(u"powershell.exe"_q, {
		u"-NoProfile"_q,
		u"-ExecutionPolicy"_q,
		u"Bypass"_q,
		u"-WindowStyle"_q,
		u"Hidden"_q,
		u"-File"_q,
		QDir::toNativeSeparators(script),
	});
}
#endif // Q_OS_WIN

void Finish() {
	auto &data = Instance();
	const auto path = data.file->fileName();
	data.file->close();
	data.file = nullptr;
	const auto sha256 = QString::fromLatin1(
		data.hash->result().toHex()).toLower();
	data.hash = nullptr;
	if (!data.asset.sha256.isEmpty() && sha256 != data.asset.sha256) {
		QFile::remove(path);
		Fail(Tr(
			"The downloaded file is damaged, try again.",
			"Скачанный файл повреждён, попробуй ещё раз."));
		return;
	}
	auto status = data.status;
	status.state = State::Installing;
	SetStatus(std::move(status));
#ifdef Q_OS_WIN
	if (!LaunchInstall(path)) {
		Fail(Tr(
			"Could not start the installation.",
			"Не удалось запустить установку."));
		return;
	}
	Core::Quit();
#else // Q_OS_WIN
	UrlClickHandler::Open(data.asset.page);
#endif // Q_OS_WIN
}

void Download() {
	auto &data = Instance();
	const auto folder = UpdatesFolder();
	QDir().mkpath(folder);
	data.file = std::make_unique<QFile>(folder + '/' + data.asset.name);
	if (!data.file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		data.file = nullptr;
		Fail(Tr(
			"Could not save the update.",
			"Не удалось сохранить обновление."));
		return;
	}
	data.hash = std::make_unique<QCryptographicHash>(
		QCryptographicHash::Sha256);

	auto status = data.status;
	status.state = State::Downloading;
	status.received = 0;
	status.total = data.asset.size;
	status.error = QString();
	SetStatus(std::move(status));

	const auto reply = data.network.get(MakeRequest(data.asset.url));
	data.reply = reply;
	QObject::connect(reply, &QNetworkReply::readyRead, [=] {
		auto &data = Instance();
		if (!data.file) {
			return;
		}
		const auto bytes = reply->readAll();
		data.hash->addData(bytes);
		data.file->write(bytes);
	});
	QObject::connect(reply, &QNetworkReply::downloadProgress, [=](
			qint64 received,
			qint64 total) {
		auto status = Instance().status;
		status.received = received;
		if (total > 0) {
			status.total = total;
		}
		SetStatus(std::move(status));
	});
	QObject::connect(reply, &QNetworkReply::finished, [=] {
		reply->deleteLater();
		auto &data = Instance();
		if (!data.file) {
			return;
		}
		if (reply->error() != QNetworkReply::NoError) {
			const auto path = data.file->fileName();
			data.file = nullptr;
			data.hash = nullptr;
			QFile::remove(path);
			Fail(NetworkError());
			return;
		}
		const auto bytes = reply->readAll();
		data.hash->addData(bytes);
		data.file->write(bytes);
		Finish();
	});
}

} // namespace

QString CurrentVersion() {
	return QString::fromLatin1(ZengramVersionStr);
}

bool Portable() {
	// The setup puts its uninstaller next to Zengram.exe.
	return !QFile::exists(cExeDir() + u"unins000.exe"_q);
}

void Start() {
	auto &data = Instance();
	if (data.started) {
		return;
	}
	data.started = true;
	data.timer.setCallback([] {
		if (Enabled(Option::AutoUpdate)) {
			Fetch(false);
		}
		Instance().timer.callOnce(kCheckPeriod);
	});
	data.timer.callOnce(kFirstCheckDelay);
}

void Check() {
	Fetch(true);
}

void Install() {
	auto &data = Instance();
	const auto state = data.status.state;
	if (state == State::Downloading || state == State::Installing) {
		return;
	} else if (data.asset.url.isEmpty()) {
		Check();
		return;
	}
	Download();
}

Status Current() {
	return Instance().status;
}

rpl::producer<Status> Value() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		Instance().changes.events()
	) | rpl::map([] {
		return Instance().status;
	});
}

bool HasUpdate(const Status &status) {
	return (status.state == State::Available)
		|| (status.state == State::Downloading)
		|| (status.state == State::Installing)
		|| (status.state == State::Failed && !Instance().asset.url.isEmpty());
}

rpl::producer<bool> HasUpdateValue() {
	return Value() | rpl::map(HasUpdate) | rpl::distinct_until_changed();
}

QString ButtonText(const Status &status) {
	switch (status.state) {
	case State::Downloading:
		return (status.total > 0)
			? Tr("Downloading update: %1%", "Загрузка обновления: %1%").arg(
				int(status.received * 100 / status.total))
			: Tr("Downloading update...", "Загрузка обновления...");
	case State::Installing:
		return Tr("Installing update...", "Установка обновления...");
	}
	return Tr("Update Zengram", "Обновить Zengram");
}

void ShowUpdateBox(std::shared_ptr<Ui::Show> show) {
	const auto status = Current();
	if (status.state == State::Downloading
		|| status.state == State::Installing) {
		return;
	}
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Zengram "_q + status.version));
		auto text = Tr(
			"A new version of Zengram is ready. It will be downloaded "
			"and installed, then Zengram restarts. Your chats and "
			"settings stay.",
			"Вышла новая версия Zengram. Она скачается и установится, "
			"затем Zengram перезапустится. Чаты и настройки "
			"сохранятся.");
		if (!status.notes.isEmpty()) {
			text += u"\n\n"_q + status.notes;
		}
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			rpl::single(text),
			st::boxLabel));
		box->addButton(rpl::single(Tr("Update", "Обновить")), [=] {
			box->closeBox();
			Install();
		});
		box->addButton(rpl::single(Tr("Later", "Позже")), [=] {
			box->closeBox();
		});
	}));
}

} // namespace Zengram::Updater
