#pragma once

#include <QString>

// Opening files that are named in the terminal, through the desktop portal like everything else
// (QDesktopServices uses it too).
namespace localfile {

// Whether opening the file could run it: programs, libraries, AppImages, Java archives and Windows
// programs. Scripts are text, they open in an editor.
[[nodiscard]] bool isProgram(const QString& path);

// Opens a file or directory with the default application. A program is never started: the file
// manager shows it in its directory instead.
bool open(const QString& path);

// Selects the file in the file manager, or opens its directory if the file manager cannot do that.
void reveal(const QString& path);

} // namespace localfile
