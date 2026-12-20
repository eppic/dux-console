#include "links.hpp"

#include <QRegularExpression>
#include <QSysInfo>

namespace links {

namespace {

// A scheme, then everything up to a space, a quote, an angle bracket, a control character or a
// box-drawing character (tables drawn around URLs).
const QRegularExpression& urlPattern() {
	static const QRegularExpression re(
	    QStringLiteral(R"((?<![\w/.+-])(?:(?:https?|ftp|file)://|mailto:)[^\s<>"'`\x{00}-\x{1f}\x{7f}\x{2500}-\x{259f}]+)"),
	    QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
	return re;
}

QChar opening(QChar close) {
	switch (close.unicode()) {
	case ')': return QLatin1Char('(');
	case ']': return QLatin1Char('[');
	case '}': return QLatin1Char('{');
	default: return {};
	}
}

// How much of a match is the URL: trailing sentence punctuation goes, and so does a closing
// bracket that the URL did not open.
qsizetype trimmedLength(QStringView url) {
	qsizetype len = url.size();
	while (len > 0) {
		const QChar last = url[len - 1];
		if (QStringLiteral(".,;:!?*").contains(last)) {
			len--;
			continue;
		}
		const QChar open = opening(last);
		if (!open.isNull() && url.left(len).count(open) < url.left(len).count(last)) {
			len--;
			continue;
		}
		break;
	}
	return len;
}

} // namespace

QList<Span> findUrls(QStringView text) {
	QList<Span> out;
	auto it = urlPattern().globalMatchView(text);
	while (it.hasNext()) {
		const auto m = it.next();
		const auto url = text.mid(m.capturedStart(), m.capturedLength());
		const qsizetype len = trimmedLength(url);
		// Something must follow the scheme.
		qsizetype prefix = url.indexOf(QLatin1Char(':')) + 1;
		if (url.mid(prefix).startsWith(QLatin1String("//"))) prefix += 2;
		if (len <= prefix) continue;
		out.append({m.capturedStart(), len});
	}
	return out;
}

QUrl openableUrl(const QString& link) {
	QUrl url(link, QUrl::TolerantMode);
	if (!url.isValid()) return {};
	const auto scheme = url.scheme().toLower();
	if (scheme == QLatin1String("http") || scheme == QLatin1String("https") || scheme == QLatin1String("ftp")) {
		return url.host().isEmpty() ? QUrl() : url;
	}
	if (scheme == QLatin1String("mailto")) {
		return url.path().isEmpty() ? QUrl() : url;
	}
	if (scheme == QLatin1String("file")) {
		// Programs such as `ls --hyperlink` name the machine; a file elsewhere cannot be opened here.
		const auto host = url.host();
		if (!host.isEmpty() && host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) != 0
		    && host.compare(QSysInfo::machineHostName(), Qt::CaseInsensitive) != 0) {
			return {};
		}
		url.setHost({});
		return url.path().isEmpty() ? QUrl() : url;
	}
	return {};
}

} // namespace links
