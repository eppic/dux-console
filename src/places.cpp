#include "places.hpp"

#include <algorithm>
#include <array>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace {

// Where the system and desktops mount drives. Before the system folders, which have /run.
constexpr std::array DriveFolders {"/media", "/mnt", "/run/media"};

constexpr std::array SystemFolders {"/bin", "/boot", "/dev", "/etc", "/gnu", "/lib", "/lib32", "/lib64", "/nix",
    "/opt", "/ostree", "/proc", "/root", "/run", "/sbin", "/snap", "/srv", "/sys", "/usr", "/var"};

bool isInside(const QString& path, const QString& folder) {
	return path == folder || (path.startsWith(folder) && path.at(folder.size()) == '/');
}

QString canonical(const QString& path) {
	const auto resolved = QFileInfo(path).canonicalFilePath();
	return resolved.isEmpty() ? QDir::cleanPath(path) : resolved; // it may be created later
}

bool isSystemFolder(const QString& path) {
	return std::any_of(SystemFolders.begin(), SystemFolders.end(), [&path](const char* f) { return path == QLatin1String(f); });
}

// A repository in the home folder itself (dotfiles) or in a system folder (etckeeper) would turn
// everything below into a project, so these do not count.
bool inRepository(const QString& path, const QString& home) {
	for (QString dir = path; dir.size() > 1 && dir != home; dir.truncate(std::max<qsizetype>(dir.lastIndexOf('/'), 1))) {
		// A file in worktrees and submodules.
		if (!isSystemFolder(dir) && QFileInfo::exists(dir + QStringLiteral("/.git"))) return true;
	}
	return false;
}

} // namespace

namespace places {

QString userDir(QStringView config, QStringView key, const QString& home) {
	const QString start = QStringLiteral("XDG_%1_DIR=\"").arg(key);
	QString found;
	for (const auto line: config.split('\n')) {
		const auto text = line.trimmed();
		if (!text.startsWith(start) || !text.endsWith('"') || text.size() <= start.size()) continue;
		QString value;
		const auto quoted = text.mid(start.size()).chopped(1);
		for (qsizetype i = 0; i < quoted.size(); i++) {
			if (quoted[i] == '\\' && i + 1 < quoted.size()) i++;
			value += quoted[i];
		}
		// The format allows only these two; the last line for a folder counts, as in a shell.
		if (value == QLatin1String("$HOME") || value.startsWith(QLatin1String("$HOME/"))) found = QDir::cleanPath(home + value.mid(5));
		else if (value.startsWith('/')) found = QDir::cleanPath(value);
	}
	return found;
}

const Places& standard() {
	static const Places found = [] {
		Places p;
		p.home = canonical(QDir::homePath());
		const auto add = [&p](const QString& kind, const QString& path) {
			// A folder set to the home folder means that there is none.
			if (const auto real = canonical(path); !path.isEmpty() && real != p.home) p.folders.append({kind, real});
		};
		// Qt reads user-dirs.dirs for these.
		using Paths = QStandardPaths;
		const auto desktop = Paths::writableLocation(Paths::DesktopLocation);
		// Without a desktop in the settings, a folder with the default name still is one.
		add(QStringLiteral("desktop"), canonical(desktop) == p.home ? QDir::homePath() + QStringLiteral("/Desktop") : desktop);
		add(QStringLiteral("documents"), Paths::writableLocation(Paths::DocumentsLocation));
		add(QStringLiteral("downloads"), Paths::writableLocation(Paths::DownloadLocation));
		add(QStringLiteral("music"), Paths::writableLocation(Paths::MusicLocation));
		add(QStringLiteral("pictures"), Paths::writableLocation(Paths::PicturesLocation));
		add(QStringLiteral("videos"), Paths::writableLocation(Paths::MoviesLocation));
		add(QStringLiteral("templates"), Paths::writableLocation(Paths::TemplatesLocation));
		add(QStringLiteral("public"), Paths::writableLocation(Paths::PublicShareLocation));
		// But not for the newest one. Without an entry it has the default name, as with Qt.
		QFile config(Paths::writableLocation(Paths::GenericConfigLocation) + QStringLiteral("/user-dirs.dirs"));
		QString projects;
		if (config.open(QFile::ReadOnly)) projects = userDir(QString::fromUtf8(config.readAll()), u"PROJECTS", QDir::homePath());
		add(QStringLiteral("projects"), projects.isEmpty() ? QDir::homePath() + QStringLiteral("/Projects") : projects);
		return p;
	}();
	return found;
}

QString kindOf(const QString& path, const Places& places) {
	if (!path.startsWith('/')) return {};
	if (path == places.home) return QStringLiteral("home");
	if (inRepository(path, places.home)) return QStringLiteral("repository");

	// The innermost one, if one is inside another.
	const std::pair<QString, QString>* best = nullptr;
	for (const auto& folder: places.folders) {
		if (isInside(path, folder.second) && (!best || folder.second.size() > best->second.size())) best = &folder;
	}
	if (best) return best->first;

	// Homes can be in a system folder: /root, or /var/home.
	if (isInside(path, places.home)) return {};
	const auto inOneOf = [&path](const auto& folders) {
		return std::any_of(folders.begin(), folders.end(), [&path](const char* f) { return isInside(path, QLatin1String(f)); });
	};
	if (inOneOf(DriveFolders)) return QStringLiteral("drive");
	if (path == QLatin1String("/") || inOneOf(SystemFolders)) return QStringLiteral("system");
	return {};
}

} // namespace places
