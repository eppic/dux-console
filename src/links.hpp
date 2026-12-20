#pragma once

#include <QList>
#include <QString>
#include <QStringView>
#include <QUrl>

// Links in terminal text: URLs written out in the output, and which link targets may be opened.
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

// What opening `link` would open, or an invalid URL if it must not be opened: only http, https,
// ftp, mailto and file are allowed, and files only on this machine.
[[nodiscard]] QUrl openableUrl(const QString& link);

} // namespace links
