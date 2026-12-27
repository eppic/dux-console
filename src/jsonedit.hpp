#pragma once

#include <QByteArray>
#include <QJsonValue>
#include <QStringList>

// Changes single values in a JSON text and leaves everything else as it was written: order,
// indentation and entries nobody knows.
namespace jsonedit {

// Replaces the value at `path` (a key, or keys of nested objects) or adds it after the last entry.
// `json` has to be a valid document with an object at the top.
[[nodiscard]] QByteArray set(const QByteArray& json, const QStringList& path, const QJsonValue& value);

} // namespace jsonedit
