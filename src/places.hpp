#pragma once

#include <utility>

#include <QList>
#include <QString>
#include <QStringView>

// What kind of place a folder is, for the icon of its tab.
namespace places {

// All paths are canonical: a shell's folder is known only with its symlinks resolved.
struct Places {
	QString home;
	QList<std::pair<QString, QString>> folders; // kind and path of the user's standard folders
};

// The user's folders, as the desktop has them set up (xdg-user-dirs), in any language. Read once.
[[nodiscard]] const Places& standard();

// The value of a folder in the text of a user-dirs.dirs file ("" if it is not in there), with $HOME
// put in. `key` is the part between "XDG_" and "_DIR".
[[nodiscard]] QString userDir(QStringView config, QStringView key, const QString& home);

// "home" (only the home folder itself), "repository" (a folder under version control with git),
// "desktop", "documents", "downloads", "music", "pictures", "videos", "templates", "public",
// "projects", "drive" (mounted), "system", or "" for any other. Folders inside count as the place.
[[nodiscard]] QString kindOf(const QString& path, const Places& places);

} // namespace places
