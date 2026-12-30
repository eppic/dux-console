#include "commandline.hpp"

#include <algorithm>

#include <QRegularExpression>

std::optional<QStringList> splitCommandLine(const QString& command) {
	QStringList words;
	QString word;
	bool inWord = false; // also true for a word made of empty quotes
	enum class Quote { None, Single, Double } quote = Quote::None;

	for (qsizetype i = 0; i < command.size(); i++) {
		const QChar c = command[i];
		switch (quote) {
		case Quote::Single:
			if (c == QLatin1Char('\'')) quote = Quote::None;
			else word += c;
			break;
		case Quote::Double:
			if (c == QLatin1Char('"')) {
				quote = Quote::None;
			} else if (c == QLatin1Char('\\') && i + 1 < command.size()
			           && QStringLiteral("\"\\$`").contains(command[i + 1])) {
				word += command[++i];
			} else {
				word += c;
			}
			break;
		case Quote::None:
			if (c == QLatin1Char(' ') || c == QLatin1Char('\t') || c == QLatin1Char('\n')) {
				if (inWord) words << word;
				word.clear();
				inWord = false;
			} else if (c == QLatin1Char('\'')) {
				quote = Quote::Single;
				inWord = true;
			} else if (c == QLatin1Char('"')) {
				quote = Quote::Double;
				inWord = true;
			} else if (c == QLatin1Char('\\')) {
				if (i + 1 < command.size()) word += command[++i];
				inWord = true;
			} else {
				word += c;
				inWord = true;
			}
			break;
		}
	}
	if (quote != Quote::None) return std::nullopt;
	if (inWord) words << word;
	return words;
}

QString quoteForShell(const QString& word) {
	static const auto Plain = QStringLiteral("/._-+,:@");
	const bool plain = !word.isEmpty() && std::ranges::all_of(word, [](QChar c) { return c.isLetterOrNumber() || Plain.contains(c); });
	if (plain) return word;
	auto out = word;
	// Written outside the quotes: fish knows a backslash inside of them, the others do not.
	out.replace(QRegularExpression(QStringLiteral(R"((['\\]))")), QStringLiteral(R"('\\1')"));
	return QLatin1Char('\'') + out + QLatin1Char('\'');
}
