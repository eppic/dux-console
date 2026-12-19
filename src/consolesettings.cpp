#include "consolesettings.hpp"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeySequence>
#include <QStandardPaths>

namespace {

bool readString(const QJsonObject& o, const char* key, QString& out) {
	const auto v = o.value(QLatin1String(key));
	if (!v.isString()) return false;
	out = v.toString().trimmed();
	return true;
}

bool readInt(const QJsonObject& o, const char* key, int min, int max, int& out) {
	const auto v = o.value(QLatin1String(key));
	if (!v.isDouble()) return false;
	const auto n = v.toDouble();
	if (n < min || n > max) return false;
	out = static_cast<int>(n);
	return true;
}

// A string or an array of strings; every entry must be a valid key sequence.
// An empty string or array disables the action.
bool readKeys(const QJsonValue& v, QStringList& out) {
	QStringList keys;
	auto accept = [&](const QString& raw) {
		// Qt names these keys PgUp/PgDown; accept the long spelling too.
		auto text = raw.trimmed();
		if (text.isEmpty()) return true;
		text.replace(QStringLiteral("PageUp"), QStringLiteral("PgUp"), Qt::CaseInsensitive);
		text.replace(QStringLiteral("PageDown"), QStringLiteral("PgDown"), Qt::CaseInsensitive);
		const auto seq = QKeySequence::fromString(text);
		if (seq.isEmpty()) return false;
		for (int i = 0; i < seq.count(); i++) {
			if (seq[i].key() == Qt::Key_unknown) return false;
		}
		keys << text;
		return true;
	};

	if (v.isString()) {
		if (!accept(v.toString())) return false;
	} else if (v.isArray()) {
		for (const auto& e: v.toArray()) {
			if (!e.isString() || !accept(e.toString())) return false;
		}
	} else {
		return false;
	}
	out = keys;
	return true;
}

} // namespace

std::map<QString, QStringList> ConsoleSettings::defaultKeybinds() {
	std::map<QString, QStringList> m {
	    {"newTab", {"Ctrl+Shift+T"}},
	    {"closeTab", {"Ctrl+Shift+W"}},
	    {"nextTab", {"Ctrl+Tab", "Ctrl+Shift+PgDown"}},
	    {"previousTab", {"Ctrl+Shift+Tab", "Ctrl+Shift+PgUp"}},
	    {"copy", {"Ctrl+Shift+C"}},
	    {"paste", {"Ctrl+Shift+V"}},
	};
	for (int i = 1; i <= 9; i++) m[QStringLiteral("gotoTab%1").arg(i)] = {QStringLiteral("Alt+%1").arg(i)};
	return m;
}

QVariantMap ConsoleSettings::keybinds() const {
	QVariantMap out;
	for (const auto& [action, keys]: this->mValues.keybinds) out.insert(action, keys);
	return out;
}

QString ConsoleSettings::defaultPath() {
	return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
	     + QStringLiteral("/starch-console/settings.json");
}

QByteArray ConsoleSettings::stripJsonc(const QByteArray& json) {
	QByteArray out = json;
	const auto n = static_cast<qsizetype>(out.size());

	// Pass 1: comments become spaces (newlines stay).
	bool inString = false;
	for (qsizetype i = 0; i < n; i++) {
		const char c = out[i];
		if (inString) {
			if (c == '\\') i++;
			else if (c == '"') inString = false;
		} else if (c == '"') {
			inString = true;
		} else if (c == '/' && i + 1 < n && out[i + 1] == '/') {
			while (i < n && out[i] != '\n') out[i++] = ' ';
		} else if (c == '/' && i + 1 < n && out[i + 1] == '*') {
			out[i] = out[i + 1] = ' ';
			i += 2;
			while (i < n && !(out[i] == '*' && i + 1 < n && out[i + 1] == '/')) {
				if (out[i] != '\n') out[i] = ' ';
				i++;
			}
			if (i < n) out[i] = ' ';
			if (i + 1 < n) out[i + 1] = ' ';
			i++;
		}
	}

	// Pass 2: a comma directly before } or ] is dropped.
	inString = false;
	for (qsizetype i = 0; i < n; i++) {
		const char c = out[i];
		if (inString) {
			if (c == '\\') i++;
			else if (c == '"') inString = false;
		} else if (c == '"') {
			inString = true;
		} else if (c == ',') {
			qsizetype j = i + 1;
			while (j < n && (out[j] == ' ' || out[j] == '\t' || out[j] == '\n' || out[j] == '\r')) j++;
			if (j < n && (out[j] == '}' || out[j] == ']')) out[i] = ' ';
		}
	}
	return out;
}

bool ConsoleSettings::parse(const QByteArray& json, Values& out, QString* error) {
	const auto clean = stripJsonc(json);
	QJsonParseError err;
	const auto doc = QJsonDocument::fromJson(clean, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject()) {
		if (error) {
			if (err.error == QJsonParseError::NoError) {
				*error = QStringLiteral("the top level must be an object");
			} else {
				const auto before = clean.left(err.offset);
				const auto line = before.count('\n') + 1;
				const auto col = err.offset - (before.lastIndexOf('\n') + 1) + 1;
				*error = QStringLiteral("%1 (line %2, column %3)").arg(err.errorString()).arg(line).arg(col);
			}
		}
		return false;
	}
	const auto o = doc.object();

	Values v; // start from defaults: a removed key goes back to its default
	readString(o, "fontFamily", v.fontFamily);
	readString(o, "command", v.command);
	readString(o, "workingDirectory", v.workingDirectory);

	if (const auto n = o.value("fontSize"); n.isDouble() && n.toDouble() > 0) v.fontSize = n.toDouble();

	if (QString style; readString(o, "cursorStyle", style)) {
		if (style == "block" || style == "bar" || style == "underline") v.cursorStyle = style;
	}
	if (const auto b = o.value("cursorBlink"); b.isBool()) v.cursorBlink = b.toBool();

	if (QString v2; readString(o, "tabBar", v2)) {
		if (v2 == "always" || v2 == "multiple") v.tabBar = v2;
	}
	if (QString v2; readString(o, "newTabDirectory", v2)) {
		if (v2 == "active" || v2 == "home") v.newTabDirectory = v2;
	}
	if (const auto kb = o.value("keybinds"); kb.isObject()) {
		const auto obj = kb.toObject();
		for (auto it = v.keybinds.begin(); it != v.keybinds.end(); ++it) {
			if (obj.contains(it->first)) readKeys(obj.value(it->first), it->second);
		}
	}

	readInt(o, "scrollbackLines", 0, 1000000, v.scrollbackLines);
	readInt(o, "paddingX", 0, 1000, v.paddingX);
	readInt(o, "paddingY", 0, 1000, v.paddingY);

	out = v;
	return true;
}

ConsoleSettings::ConsoleSettings(QObject* parent): QObject(parent) {
	this->mDebounce.setSingleShot(true);
	this->mDebounce.setInterval(150);
	QObject::connect(&this->mDebounce, &QTimer::timeout, this, &ConsoleSettings::reload);
	QObject::connect(&this->mWatcher, &QFileSystemWatcher::fileChanged, &this->mDebounce, qOverload<>(&QTimer::start));
	QObject::connect(&this->mWatcher, &QFileSystemWatcher::directoryChanged, &this->mDebounce, qOverload<>(&QTimer::start));
	this->load(defaultPath());
}

void ConsoleSettings::load(const QString& path) {
	this->mPath = path;
	this->reload();
}

void ConsoleSettings::reload() {
	Values next; // defaults when the file does not exist

	QFile file(this->mPath);
	if (file.open(QIODevice::ReadOnly)) {
		const auto data = file.readAll();
		if (data.trimmed().isEmpty()) {
			// empty file: all defaults
		} else if (QString error; !parse(data, next, &error)) {
			// A half-saved file must not reset the running app: keep what we have.
			if (!this->mWarnedInvalid) qWarning().noquote() << "ignoring invalid settings file" << this->mPath << "-" << error;
			this->mWarnedInvalid = true;
			this->rewatch();
			return;
		}
	}
	this->mWarnedInvalid = false;

	this->rewatch();
	if (next == this->mValues) return;
	this->mValues = next;
	emit this->changed();
}

void ConsoleSettings::rewatch() {
	// Editors that save by rename drop the file watch, so it is re-armed after every
	// reload. The nearest existing directory is watched too, to notice the file (or
	// its folder) being created later.
	const auto files = this->mWatcher.files();
	const auto dirs = this->mWatcher.directories();
	if (!files.isEmpty()) this->mWatcher.removePaths(files);
	if (!dirs.isEmpty()) this->mWatcher.removePaths(dirs);

	if (QFileInfo::exists(this->mPath)) this->mWatcher.addPath(this->mPath);

	QDir dir = QFileInfo(this->mPath).absoluteDir();
	while (!dir.exists() && dir.cdUp()) {}
	if (dir.exists()) this->mWatcher.addPath(dir.absolutePath());
}
