#pragma once

#include <functional>

#include <QList>
#include <QString>
#include <QStringView>
#include <QUrl>

// Links in terminal text: URLs and files written out in the output, and which targets may be opened.
namespace links {

struct Span {
	qsizetype start = 0;
	qsizetype length = 0;

	bool operator==(const Span&) const = default;
};

// http, https, ftp and file URLs and mailto addresses in `text`, in order. Punctuation that ends a
// sentence and brackets that close around the URL are not part of it; brackets the URL opens
// itself are kept.
[[nodiscard]] QList<Span> findUrls(QStringView text);

struct Found {
	Span span;
	QString target; // the URL as written, or the absolute path of a file
};

// The absolute path of the file or directory that a name in the text stands for, empty if there is none.
using Resolve = std::function<QString(const QString& name)>;

// The URLs in `text`, then every name in it that `resolve` knows. A position behind a name
// (`foo.cpp:42:7`, `foo.cpp(42)`) or a message (`foo.cpp:text`) is not part of it.
[[nodiscard]] QList<Found> findLinks(QStringView text, const Resolve& resolve);

// What opening `link` would open, or an invalid URL if it must not be opened: only http, https,
// ftp, mailto and file are allowed, and files only on this machine.
[[nodiscard]] QUrl openableUrl(const QString& link);

} // namespace links
