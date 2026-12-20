#include "commandline.hpp"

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
