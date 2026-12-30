#include "localfile.hpp"

#include <algorithm>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QUrl>

namespace localfile {

bool isProgram(const QString& path) {
	const QFileInfo info(path);
	if (!info.isFile()) return false;
	const auto type = QMimeDatabase().mimeTypeForFile(info);
	if (type.inherits(QStringLiteral("text/plain"))) return false;
	if (type.isDefault()) return info.isExecutable(); // unknown content
	static const QStringList programs = {"application/x-executable", "application/x-sharedlib", "application/vnd.appimage", "application/x-iso9660-appimage",
	    "application/java-archive", "application/vnd.microsoft.portable-executable", "application/x-dosexec", "application/x-ms-dos-executable", "application/x-msi"};
	return std::any_of(programs.begin(), programs.end(), [&type](const QString& name) { return type.inherits(name); });
}

bool open(const QString& path) {
	if (!QFileInfo::exists(path)) return false;
	if (isProgram(path)) {
		reveal(path);
		return true;
	}
	return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void reveal(const QString& path) {
	auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("/org/freedesktop/FileManager1"),
	    QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
	call << QStringList {QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)} << QString();
	auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call));
	QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [watcher, path] {
		if (QDBusPendingReply<>(*watcher).isError()) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
		watcher->deleteLater();
	});
}

} // namespace localfile
