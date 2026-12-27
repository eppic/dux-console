#include "jsonedit.hpp"

#include <vector>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

struct Member {
	QString key;
	qsizetype keyStart;
	qsizetype valueStart;
	qsizetype valueEnd;
};

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

qsizetype skipSpace(const QByteArray& json, qsizetype at) {
	while (at < json.size() && isSpace(json[at])) at++;
	return at;
}

// `at` is the opening quote; returns the place after the closing one.
qsizetype skipString(const QByteArray& json, qsizetype at) {
	for (at++; at < json.size() && json[at] != '"'; at++) {
		if (json[at] == '\\') at++;
	}
	return at + 1;
}

qsizetype skipValue(const QByteArray& json, qsizetype at) {
	if (json[at] == '"') return skipString(json, at);
	if (json[at] != '{' && json[at] != '[') {
		while (at < json.size() && !isSpace(json[at]) && json[at] != ',' && json[at] != '}' && json[at] != ']') at++;
		return at;
	}
	int depth = 0;
	while (at < json.size()) {
		const char c = json[at];
		if (c == '"') {
			at = skipString(json, at);
			continue;
		}
		at++;
		if (c == '{' || c == '[') depth++;
		else if ((c == '}' || c == ']') && --depth == 0) break;
	}
	return at;
}

// The entries of the object that opens at `at`.
std::vector<Member> membersOf(const QByteArray& json, qsizetype at) {
	std::vector<Member> members;
	at = skipSpace(json, at + 1);
	while (at < json.size() && json[at] == '"') {
		const auto keyEnd = skipString(json, at);
		const auto key = QJsonDocument::fromJson('[' + json.sliced(at, keyEnd - at) + ']').array().at(0).toString();
		const auto value = skipSpace(json, skipSpace(json, keyEnd) + 1); // over the colon
		const auto end = skipValue(json, value);
		members.push_back({key, at, value, end});
		at = skipSpace(json, end);
		if (at < json.size() && json[at] == ',') at = skipSpace(json, at + 1);
	}
	return members;
}

QByteArray textOf(const QJsonValue& value) {
	if (value.isArray()) {
		QByteArrayList parts;
		for (const auto& entry: value.toArray()) parts << textOf(entry);
		return '[' + parts.join(", ") + ']';
	}
	if (value.isObject()) return QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
	const auto list = QJsonDocument(QJsonArray {value}).toJson(QJsonDocument::Compact);
	return list.sliced(1, list.size() - 2);
}

// The spaces at the start of the line `at` is in.
QByteArray indentOf(const QByteArray& json, qsizetype at) {
	const auto start = at == 0 ? 0 : json.lastIndexOf('\n', at - 1) + 1;
	auto end = start;
	while (end < at && (json[end] == ' ' || json[end] == '\t')) end++;
	return json.sliced(start, end - start);
}

QByteArray setIn(const QByteArray& json, qsizetype object, const QStringList& path, const QJsonValue& value) {
	const auto members = membersOf(json, object);
	const auto rest = path.sliced(1);

	// A key written twice counts with its last value.
	for (auto m = members.rbegin(); m != members.rend(); ++m) {
		if (m->key != path.first()) continue;
		if (!rest.isEmpty() && json[m->valueStart] == '{') return setIn(json, m->valueStart, rest, value);
		auto text = json;
		QJsonValue replacement = value;
		for (auto key = rest.rbegin(); key != rest.rend(); ++key) replacement = QJsonObject {{*key, replacement}};
		return text.replace(m->valueStart, m->valueEnd - m->valueStart, textOf(replacement));
	}

	QJsonValue added = value;
	for (auto key = rest.rbegin(); key != rest.rend(); ++key) added = QJsonObject {{*key, added}};
	const auto entry = textOf(path.first()) + ": " + textOf(added);
	auto text = json;
	if (members.empty()) {
		const auto indent = indentOf(json, object);
		const auto close = skipSpace(json, object + 1);
		return text.replace(object + 1, close - object - 1, '\n' + indent + "  " + entry + '\n' + indent);
	}
	// Set apart like the last entry.
	const auto& last = members.back();
	auto gapStart = last.keyStart;
	while (gapStart > 0 && isSpace(json[gapStart - 1])) gapStart--;
	const auto gap = json.sliced(gapStart, last.keyStart - gapStart);
	const auto line = gap.lastIndexOf('\n');
	const bool windows = line > 0 && gap[line - 1] == '\r';
	const auto separator = line < 0 ? QByteArray(", ") : (windows ? ",\r" : ",") + gap.sliced(line);
	return text.insert(last.valueEnd, separator + entry);
}

} // namespace

QByteArray jsonedit::set(const QByteArray& json, const QStringList& path, const QJsonValue& value) {
	const auto object = json.indexOf('{');
	if (object < 0 || path.isEmpty()) return json;
	return setIn(json, object, path, value);
}
