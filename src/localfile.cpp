#include "localfile.hpp"

#include <algorithm>

#include <fcntl.h>
#include <unistd.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDesktopServices>
#include <QFile>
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
	// Opens the default file manager with the file selected.
	const int fd = ::open(QFile::encodeName(path).constData(), O_PATH | O_CLOEXEC);
	auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
	    QStringLiteral("org.freedesktop.portal.OpenURI"), QStringLiteral("OpenDirectory"));
	call << QString() << QVariant::fromValue(QDBusUnixFileDescriptor(fd)) << QVariantMap(); // copies the descriptor
	if (fd >= 0) ::close(fd);
	auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call));
	QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [watcher, path] {
		if (watcher->isError()) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
		watcher->deleteLater();
	});
}

} // namespace localfile
