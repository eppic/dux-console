#pragma once

#include <QStringList>
#include <optional>

// Splits a command the way a shell splits its words: blanks separate them, 'single quotes' keep
// everything as written, "double quotes" keep everything but \" \\ \$ and \`, and a backslash
// outside quotes keeps the next character. Nothing is expanded ($VAR, ~, *). Quoted parts next to
// each other form one word; '' is an empty word. Returns nothing if a quote is not closed.
[[nodiscard]] std::optional<QStringList> splitCommandLine(const QString& command);

// One word for a shell (sh, bash, zsh and fish), quoted only if it has to be.
[[nodiscard]] QString quoteForShell(const QString& word);
