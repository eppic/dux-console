#include "links.hpp"

#include <algorithm>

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

QList<Found> findLinks(QStringView text, const Resolve& resolve) {
	QList<Found> out;
	for (const auto& span: findUrls(text)) out.append({span, text.mid(span.start, span.length).toString()});
	auto add = [&](qsizetype start, qsizetype length) {
		const auto name = text.mid(start, length);
		if (std::none_of(name.begin(), name.end(), [](QChar c) { return c.isLetterOrNumber(); })) return false;
		const auto path = resolve(name.toString());
		if (path.isEmpty()) return false;
		out.append({{start, length}, path});
		return true;
	};

	// A name with spaces is only known as one when it is quoted, as `ls` does.
	static const QRegularExpression quoted(QStringLiteral(R"re('([^'"]*\s[^'"]*)'|"([^'"]*\s[^'"]*)")re"));
	// Words end like URLs do, and at the icons some programs put before a name.
	static const QRegularExpression word(QStringLiteral(R"([^\s<>"'`|\x{00}-\x{1f}\x{7f}\x{2500}-\x{259f}\x{e000}-\x{f8ff}]+)"),
	    QRegularExpression::UseUnicodePropertiesOption);
	static const QRegularExpression position(QStringLiteral(R"([:(]\d)"));

	QList<Span> names;
	for (auto it = quoted.globalMatchView(text); it.hasNext();) {
		const auto m = it.next();
		const int group = m.capturedLength(1) > 0 ? 1 : 2;
		if (add(m.capturedStart(group), m.capturedLength(group))) names.append(out.last().span);
	}
	for (auto it = word.globalMatchView(text); it.hasNext();) {
		const auto m = it.next();
		const auto token = text.mid(m.capturedStart(), m.capturedLength());
		if (token.size() > 4096 || token.contains(QLatin1String("://"))) continue;
		if (std::any_of(names.begin(), names.end(), [&m](const Span& s) { return m.capturedStart() >= s.start && m.capturedStart() < s.start + s.length; })) continue;

		// As written first, then without what often stands around a name.
		QList<qsizetype> starts {0};
		qsizetype open = 0;
		while (open < token.size() && QStringLiteral("([{").contains(token[open])) open++;
		if (open > 0) starts.append(open);
		if (const auto equals = token.indexOf(QLatin1Char('=')); equals >= 0) starts.append(equals + 1);
		bool found = false;
		for (const auto start: starts) {
			const auto rest = token.mid(start);
			QList<qsizetype> lengths;
			auto length = [&lengths](qsizetype n) {
				if (n > 0 && !lengths.contains(n)) lengths.append(n);
			};
			length(rest.size());
			length(trimmedLength(rest));
			if (const auto p = position.matchView(rest); p.hasMatch()) length(p.capturedStart());
			length(rest.indexOf(QLatin1Char(':')));
			for (const auto n: lengths) {
				found = add(m.capturedStart() + start, n);
				if (found) break;
			}
			if (found) break;
		}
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
