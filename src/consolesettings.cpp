#include "consolesettings.hpp"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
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

} // namespace

QString ConsoleSettings::defaultPath() {
	return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
	     + QStringLiteral("/starch-console/settings.json");
}

bool ConsoleSettings::parse(const QByteArray& json, Values& out) {
	QJsonParseError err;
	const auto doc = QJsonDocument::fromJson(json, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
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
		} else if (!parse(data, next)) {
			// A half-saved file must not reset the running app: keep what we have.
			if (!this->mWarnedInvalid) qWarning() << "ignoring invalid settings file" << this->mPath;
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
