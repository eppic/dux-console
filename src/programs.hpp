#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// What kind of program runs in a terminal, for the icon of its tab.
namespace programs {

// The names a process may go by: its own, the one it was called by, and for an interpreter that of
// the script. `cmdline` is the content of /proc/<pid>/cmdline.
[[nodiscard]] QStringList namesOf(const QString& processName, const QByteArray& cmdline);

// "chatbot", "editor", "remote", "monitor", "files", or "" for any other. `processes` are the names
// of the ones in the foreground, oldest first.
[[nodiscard]] QString kindOf(const QList<QStringList>& processes);

} // namespace programs
