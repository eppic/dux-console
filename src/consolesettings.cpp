#include "consolesettings.hpp"

#include <algorithm>

#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeySequence>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include "jsonedit.hpp"

namespace {

// Reads the values of a settings object. A value that cannot be used keeps its default and is
// noted in `problems`; an empty one ("" or []) simply means the default.
struct Reader {
	const QByteArray& json;
	const QJsonObject& object;
	QStringList* problems;
	QStringList known; // every key asked for, to find the unknown ones

	// "line N: key: why", with the line where the key is written in the file, if it is found.
	void problem(const QString& key, const QString& why) const {
		if (!this->problems) return;
		qsizetype from = 0;
		if (key.contains('.')) from = std::max<qsizetype>(0, this->json.indexOf('"' + key.section('.', 0, 0).toUtf8() + '"'));
		const auto at = this->json.indexOf('"' + key.section('.', -1).toUtf8() + '"', from);
		const auto line = at < 0 ? QString() : QStringLiteral("line %1: ").arg(this->json.left(at).count('\n') + 1);
		*this->problems << line + key + ": " + why;
	}

	// The value of `key` if it is set and not empty.
	std::optional<QJsonValue> value(const char* key) {
		this->known << QLatin1String(key);
		const auto v = this->object.value(QLatin1String(key));
		if (v.isUndefined() || (v.isString() && v.toString().trimmed().isEmpty())) return std::nullopt;
		return v;
	}

	void text(const char* key, QString& out) {
		const auto v = this->value(key);
		if (!v) return;
		if (v->isString()) out = v->toString().trimmed();
		else this->problem(key, QStringLiteral("not a text"));
	}

	void choice(const char* key, const QStringList& choices, QString& out) {
		QString text;
		this->text(key, text);
		if (text.isEmpty()) return;
		if (choices.contains(text)) out = text;
		else this->problem(key, QStringLiteral("unknown value \"%1\"").arg(text));
	}

	void flag(const char* key, bool& out) {
		const auto v = this->value(key);
		if (!v) return;
		if (v->isBool()) out = v->toBool();
		else this->problem(key, QStringLiteral("not true or false"));
	}

	template <typename T>
	void number(const char* key, double min, double max, T& out) {
		const auto v = this->value(key);
		if (!v) return;
		if (!v->isDouble()) {
			this->problem(key, QStringLiteral("not a number"));
		} else if (v->toDouble() < min || v->toDouble() > max) {
			this->problem(key, QStringLiteral("%1 is outside %2 to %3").arg(v->toDouble()).arg(min).arg(max));
		} else {
			out = static_cast<T>(v->toDouble());
		}
	}

	// A key sequence or a list of them; "none" turns the action off.
	void keys(const QString& action, const QJsonValue& v, QStringList& out) const {
		const auto key = QStringLiteral("keybinds.") + action;
		if (v.isString() && v.toString().trimmed() == QLatin1String("none")) {
			out.clear();
			return;
		}
		QJsonArray entries;
		if (v.isString()) entries.append(v);
		else if (v.isArray()) entries = v.toArray();
		else return this->problem(key, QStringLiteral("not a key or a list of keys"));

		QStringList result;
		for (const auto& e: entries) {
			// Qt names these keys PgUp/PgDown; the long spelling works too.
			auto text = e.toString().trimmed();
			if (text.isEmpty()) continue;
			text.replace(QStringLiteral("PageUp"), QStringLiteral("PgUp"), Qt::CaseInsensitive);
			text.replace(QStringLiteral("PageDown"), QStringLiteral("PgDown"), Qt::CaseInsensitive);
			const auto seq = QKeySequence::fromString(text);
			bool valid = e.isString() && !seq.isEmpty();
			for (int i = 0; valid && i < seq.count(); i++) valid = seq[i].key() != Qt::Key_unknown;
			if (!valid) return this->problem(key, QStringLiteral("invalid key \"%1\"").arg(e.isString() ? e.toString() : QStringLiteral("?")));
			result << seq.toString(QKeySequence::PortableText); // one spelling, to compare them
		}
		if (!result.isEmpty()) out = result; // empty: the default stays
	}
};

} // namespace

std::map<QString, QStringList> ConsoleSettings::defaultKeybinds() {
	std::map<QString, QStringList> m {
	    {"newTab", {"Ctrl+Shift+T"}},
	    {"newWindow", {"Ctrl+Shift+N"}},
	    {"closeTab", {"Ctrl+Shift+W"}},
	    {"closeWindow", {"Ctrl+Shift+Q"}},
	    {"nextTab", {"Ctrl+Tab", "Ctrl+Shift+PgDown"}},
	    {"previousTab", {"Ctrl+Shift+Tab", "Ctrl+Shift+PgUp"}},
	    {"copy", {"Ctrl+Shift+C"}},
	    {"paste", {"Ctrl+Shift+V"}},
	    {"allAction", {"Ctrl+Shift+A"}}, // select all, see the allAction setting
	    {"copyOutput", {"Ctrl+Shift+L"}}, // of the last command
	    {"previousCommand", {"Ctrl+Shift+Up"}},
	    {"nextCommand", {"Ctrl+Shift+Down"}},
	    {"clearScreen", {}}, // only from the menu unless bound
	    {"find", {"Ctrl+Shift+F"}},
	    {"findNext", {"F3"}},          // next goes up into older output
	    {"findPrevious", {"Shift+F3"}},
	    {"zoomIn", {"Ctrl++", "Ctrl+="}},
	    {"zoomOut", {"Ctrl+-"}},
	    {"zoomReset", {"Ctrl+0"}},
	    {"fullscreen", {"Ctrl+Return", "F11"}},
	    {"openFileManager", {}},
	    {"toggleMenu", {}},
	    {"openSettings", {"Ctrl+,"}},
	    {"openShortcuts", {}},
	};
	for (int i = 1; i <= 9; i++) m[QStringLiteral("gotoTab%1").arg(i)] = {QStringLiteral("Alt+%1").arg(i)};
	return m;
}

QVariantMap ConsoleSettings::keybinds() const {
	QVariantMap out;
	for (const auto& [action, keys]: this->mValues.keybinds) out.insert(action, keys);
	return out;
}

QVariantMap ConsoleSettings::defaultKeys() const {
	QVariantMap out;
	for (const auto& [action, keys]: defaultKeybinds()) out.insert(action, keys);
	return out;
}

QString ConsoleSettings::defaultPath() {
	return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
	     + QStringLiteral("/dux/console/settings.json");
}

bool ConsoleSettings::parse(const QByteArray& json, Values& out, QString* error, QStringList* problems) {
	QJsonParseError err;
	const auto doc = QJsonDocument::fromJson(json, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject()) {
		if (error) {
			if (err.error == QJsonParseError::NoError) {
				*error = QStringLiteral("the top level must be an object");
			} else {
				const auto before = json.left(err.offset);
				const auto line = before.count('\n') + 1;
				const auto col = err.offset - (before.lastIndexOf('\n') + 1) + 1;
				*error = QStringLiteral("line %1, column %2: %3").arg(line).arg(col).arg(err.errorString());
			}
		}
		return false;
	}
	const auto o = doc.object();
	Reader r {json, o, problems, {}};

	Values v; // start from defaults: a removed key goes back to its default
	r.text("fontFamily", v.fontFamily);
	r.text("command", v.command);
	r.text("workingDirectory", v.workingDirectory);
	r.flag("shellIntegration", v.shellIntegration);
	r.number("fontSize", 1, 200, v.fontSize);
	r.choice("cursorStyle", {"block", "bar", "underline"}, v.cursorStyle);
	r.flag("cursorBlink", v.cursorBlink);
	r.number("scrollbackLines", 0, 1000000, v.scrollbackLines);
	r.number("scrollbackMemory", 0, 1000000, v.scrollbackMemory);
	r.number("imageMemory", 0, 4000, v.imageMemory);
	r.number("paddingX", 0, 1000, v.paddingX);
	r.number("paddingY", 0, 1000, v.paddingY);
	r.choice("tabBar", {"always", "multiple"}, v.tabBar);
	r.choice("newTabButton", {"left", "right", "off"}, v.newTabButton);
	r.choice("newTabDirectory", {"active", "home"}, v.newTabDirectory);
	r.choice("newWindowDirectory", {"active", "home"}, v.newWindowDirectory);
	r.choice("scrollbar", {"auto", "always", "never"}, v.scrollbar);
	r.choice("minimap", {"always", "search", "never"}, v.minimap);
	r.choice("confirmClose", {"never", "running", "always"}, v.confirmClose);
	r.choice("keepTabOpen", {"error", "always", "never"}, v.keepTabOpen);
	r.choice("findBarPosition", {"topLeft", "topCenter", "topRight", "bottomLeft", "bottomCenter", "bottomRight"}, v.findBarPosition);
	r.choice("allAction", {"selectAndCopy", "select"}, v.allAction);
	r.choice("linkClick", {"ctrl", "click", "off"}, v.linkClick);
	r.choice("middleClick", {"paste", "scroll"}, v.middleClick);
	r.choice("mouseShiftCapture", {"app", "never"}, v.mouseShiftCapture);
	r.choice("programClipboard", {"write", "readWrite", "off"}, v.programClipboard);
	r.choice("zoomScope", {"tab", "window", "all"}, v.zoomScope);
	r.flag("zoomWheel", v.zoomWheel);
	r.flag("zoomHint", v.zoomHint);
	r.choice("bell", {"visual", "sound", "both", "off"}, v.bell);
	r.flag("programNotify", v.programNotify);
	r.flag("progressBar", v.progressBar);
	r.flag("drawBoxCharacters", v.drawBoxCharacters);
	r.flag("ligatures", v.ligatures);
	r.flag("passwordLock", v.passwordLock);
	r.flag("passwordNotify", v.passwordNotify);
	r.flag("pasteProtection", v.pasteProtection);
	r.flag("commandNotify", v.commandNotify);
	r.number("commandNotifyAfter", 1, 86400, v.commandNotifyAfter);
	r.flag("copyHint", v.copyHint);
	r.choice("theme", {"auto", "light", "dark"}, v.theme);
	r.choice("colorSource", {"auto", "preset"}, v.colorSource);
	r.choice("preset", {"purple", "blue", "green", "orange", "red", "cyan", "pink", "amber", "coral", "monochrome"}, v.preset);
	r.flag("alwaysBlack", v.alwaysBlack);
	r.choice("minimumContrast", {"off", "light", "dark", "both"}, v.minimumContrast);
	r.number("opacity", 0, 100, v.opacity);
	r.flag("backgroundBlur", v.backgroundBlur);
	r.choice("motionDuration", {"off", "shorter", "short", "medium", "long", "longer"}, v.motionDuration);
	r.flag("reduceMotion", v.reduceMotion);
	r.flag("linkUnderlineAll", v.linkUnderlineAll);
	r.choice("newTabPosition", {"next", "end"}, v.newTabPosition);
	r.choice("tabSwitch", {"order", "recent"}, v.tabSwitch);
	r.flag("folderIcons", v.folderIcons);
	r.flag("programIcons", v.programIcons);

	if (const auto kb = r.value("keybinds"); kb && !kb->isObject()) {
		r.problem("keybinds", QStringLiteral("not an object"));
	} else if (kb) {
		const auto actions = kb->toObject();
		for (auto it = actions.begin(); it != actions.end(); ++it) {
			const auto found = v.keybinds.find(it.key());
			if (found == v.keybinds.end()) r.problem("keybinds." + it.key(), QStringLiteral("unknown action"));
			else r.keys(it.key(), it.value(), found->second);
		}
	}

	for (const auto& key: o.keys()) {
		if (!r.known.contains(key)) r.problem(key, QStringLiteral("unknown setting"));
	}
	// In the order of the file.
	if (problems) {
		std::stable_sort(problems->begin(), problems->end(), [](const QString& a, const QString& b) {
			return a.mid(5).section(':', 0, 0).toInt() < b.mid(5).section(':', 0, 0).toInt();
		});
	}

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
	QStringList problems;
	QString fileError;

	QFile file(this->mPath);
	if (file.open(QIODevice::ReadOnly)) {
		const auto data = file.readAll();
		if (QString error; !data.trimmed().isEmpty() && !parse(data, next, &error, &problems)) {
			// A half-saved file must not reset the running app: keep what we have.
			next = this->mValues;
			fileError = error;
			problems = {error + QStringLiteral(" (the last valid settings stay)")};
		}
	}
	this->rewatch();

	for (const auto& problem: problems) qWarning().noquote() << "settings" << this->mPath << "-" << problem;
	this->mFileError = fileError; // part of the problems, which tell when it changes
	if (problems != this->mProblems || !problems.isEmpty()) {
		this->mProblems = problems;
		emit this->problemsChanged();
	}
	if (next == this->mValues) return;
	this->mValues = next;
	emit this->changed();
}

QVariantMap ConsoleSettings::toMap(const Values& v) {
	return {
	    {"theme", v.theme},
	    {"colorSource", v.colorSource},
	    {"preset", v.preset},
	    {"alwaysBlack", v.alwaysBlack},
	    {"minimumContrast", v.minimumContrast},
	    {"opacity", v.opacity},
	    {"backgroundBlur", v.backgroundBlur},
	    {"motionDuration", v.motionDuration},
	    {"reduceMotion", v.reduceMotion},
	    {"fontFamily", v.fontFamily},
	    {"fontSize", v.fontSize},
	    {"cursorStyle", v.cursorStyle},
	    {"cursorBlink", v.cursorBlink},
	    {"scrollbackLines", v.scrollbackLines},
	    {"scrollbackMemory", v.scrollbackMemory},
	    {"imageMemory", v.imageMemory},
	    {"paddingX", v.paddingX},
	    {"paddingY", v.paddingY},
	    {"command", v.command},
	    {"workingDirectory", v.workingDirectory},
	    {"shellIntegration", v.shellIntegration},
	    {"tabBar", v.tabBar},
	    {"newTabButton", v.newTabButton},
	    {"newTabDirectory", v.newTabDirectory},
	    {"newWindowDirectory", v.newWindowDirectory},
	    {"scrollbar", v.scrollbar},
	    {"minimap", v.minimap},
	    {"confirmClose", v.confirmClose},
	    {"keepTabOpen", v.keepTabOpen},
	    {"findBarPosition", v.findBarPosition},
	    {"allAction", v.allAction},
	    {"linkClick", v.linkClick},
	    {"middleClick", v.middleClick},
	    {"mouseShiftCapture", v.mouseShiftCapture},
	    {"programClipboard", v.programClipboard},
	    {"zoomScope", v.zoomScope},
	    {"zoomWheel", v.zoomWheel},
	    {"zoomHint", v.zoomHint},
	    {"bell", v.bell},
	    {"programNotify", v.programNotify},
	    {"progressBar", v.progressBar},
	    {"drawBoxCharacters", v.drawBoxCharacters},
	    {"ligatures", v.ligatures},
	    {"passwordLock", v.passwordLock},
	    {"passwordNotify", v.passwordNotify},
	    {"pasteProtection", v.pasteProtection},
	    {"commandNotify", v.commandNotify},
	    {"commandNotifyAfter", v.commandNotifyAfter},
	    {"copyHint", v.copyHint},
	    {"linkUnderlineAll", v.linkUnderlineAll},
	    {"newTabPosition", v.newTabPosition},
	    {"tabSwitch", v.tabSwitch},
	    {"folderIcons", v.folderIcons},
	    {"programIcons", v.programIcons},
	};
}

bool ConsoleSettings::fail(const QString& why) {
	if (!why.isEmpty()) qWarning().noquote() << "settings" << this->mPath << "-" << why;
	if (why != this->mWriteError) {
		this->mWriteError = why;
		emit this->writeErrorChanged();
	}
	return why.isEmpty();
}

std::optional<QByteArray> ConsoleSettings::readForChange() {
	QFile file(this->mPath);
	if (!file.exists()) return QByteArrayLiteral("{}\n");
	if (!file.open(QIODevice::ReadOnly)) {
		this->fail(file.errorString());
		return std::nullopt;
	}
	const auto json = file.readAll();
	if (json.trimmed().isEmpty()) return QByteArrayLiteral("{}\n");
	Values ignored;
	if (QString error; !parse(json, ignored, &error)) {
		this->fail(error);
		return std::nullopt;
	}
	return json;
}

bool ConsoleSettings::save(const QByteArray& json) {
	QDir().mkpath(QFileInfo(this->mPath).absolutePath());
	QSaveFile file(this->mPath); // follows a link to the real file and keeps the permissions
	file.setDirectWriteFallback(true);
	if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit()) return this->fail(file.errorString());
	this->fail({});
	this->reload();
	return true;
}

bool ConsoleSettings::set(const QString& key, const QVariant& value) {
	if (!toMap({}).contains(key)) return false;
	const auto old = this->readForChange();
	if (!old) return false;
	const auto json = jsonedit::set(*old, {key}, QJsonValue::fromVariant(value));

	Values result;
	QStringList problems;
	if (!parse(json, result, nullptr, &problems)) return false;
	for (const auto& problem: problems) {
		if (problem.section(": ", 1, 1) == key) return false; // not a value for this setting
	}
	return this->save(json);
}

QJsonValue ConsoleSettings::keysToJson(const QStringList& keys) {
	if (keys.isEmpty()) return QStringLiteral("none");
	if (keys.size() == 1) return keys.first();
	return QJsonArray::fromStringList(keys);
}

bool ConsoleSettings::setKeybinds(const QVariantMap& keys) {
	auto json = this->readForChange();
	if (!json) return false;
	const auto old = QJsonDocument::fromJson(*json).object().value("keybinds");
	if (!old.isUndefined() && !old.isObject()) *json = jsonedit::set(*json, {"keybinds"}, QJsonObject());

	for (auto it = keys.begin(); it != keys.end(); ++it) {
		*json = jsonedit::set(*json, {"keybinds", it.key()}, keysToJson(it.value().toStringList()));
	}
	Values result;
	QStringList problems;
	if (!parse(*json, result, nullptr, &problems)) return false;
	for (const auto& problem: problems) {
		const auto where = problem.section(": ", 1, 1);
		if (where.startsWith("keybinds.") && keys.contains(where.mid(9))) return false;
	}
	return this->save(*json);
}

QString ConsoleSettings::keyText(int key, int modifiers) {
	switch (key) {
	case 0:
	case Qt::Key_unknown:
	case Qt::Key_Shift:
	case Qt::Key_Control:
	case Qt::Key_Meta:
	case Qt::Key_Alt:
	case Qt::Key_AltGr:
	case Qt::Key_CapsLock:
	case Qt::Key_NumLock:
	case Qt::Key_ScrollLock:
	case Qt::Key_Super_L:
	case Qt::Key_Super_R:
	case Qt::Key_Hyper_L:
	case Qt::Key_Hyper_R:
	case Qt::Key_Mode_switch:
	case Qt::Key_Multi_key: return {};
	case Qt::Key_Backtab: // what Shift+Tab arrives as; shortcuts are written with Tab
		key = Qt::Key_Tab;
		modifiers |= Qt::ShiftModifier;
		break;
	default: break;
	}
	// Dead keys and input method keys cannot be written down in a way that is read back.
	if (key >= Qt::Key_Multi_key && key <= Qt::Key_Dead_Longsolidusoverlay) return {};
	// Without the keypad flag a shortcut works with the keypad's key, too.
	const auto mods = Qt::KeyboardModifiers(modifiers) & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
	const auto text = QKeySequence(QKeyCombination(mods, Qt::Key(key))).toString(QKeySequence::PortableText);
	const auto back = QKeySequence::fromString(text);
	return back.count() == 1 && back[0].key() == key ? text : QString();
}

bool ConsoleSettings::isTypingKey(int key, int modifiers) {
	const auto mods = Qt::KeyboardModifiers(modifiers);
	if (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
	if (key < Qt::Key_Escape) return true; // everything that is a character
	switch (key) {
	case Qt::Key_Escape:
	case Qt::Key_Tab:
	case Qt::Key_Backtab:
	case Qt::Key_Backspace:
	case Qt::Key_Return:
	case Qt::Key_Enter: return true;
	// With Shift programs hardly use them, and Shift+Insert is a common key to paste.
	case Qt::Key_Insert:
	case Qt::Key_Delete:
	case Qt::Key_Home:
	case Qt::Key_End:
	case Qt::Key_Left:
	case Qt::Key_Up:
	case Qt::Key_Right:
	case Qt::Key_Down:
	case Qt::Key_PageUp:
	case Qt::Key_PageDown: return !(mods & Qt::ShiftModifier);
	default: return false;
	}
}

bool ConsoleSettings::resetAll() {
	auto json = this->readForChange();
	if (!json) return false;
	const auto file = QJsonDocument::fromJson(*json).object();
	const auto defaults = toMap({});
	for (auto it = defaults.begin(); it != defaults.end(); ++it) {
		if (file.contains(it.key())) *json = jsonedit::set(*json, {it.key()}, QJsonValue::fromVariant(it.value()));
	}
	if (const auto keybinds = file.value("keybinds"); keybinds.isObject()) {
		for (const auto& [action, keys]: defaultKeybinds()) {
			if (!keybinds.toObject().contains(action)) continue;
			*json = jsonedit::set(*json, {"keybinds", action}, keysToJson(keys));
		}
	} else if (!keybinds.isUndefined()) {
		*json = jsonedit::set(*json, {"keybinds"}, QJsonObject());
	}
	return this->save(*json);
}

bool ConsoleSettings::openFile() {
	if (!QFileInfo::exists(this->mPath) && !this->save("{}\n")) return false;
	return QDesktopServices::openUrl(QUrl::fromLocalFile(this->mPath));
}

QStringList ConsoleSettings::monospaceFonts() const {
	QStringList families;
	for (const auto& family: QFontDatabase::families()) {
		if (QFontDatabase::isPrivateFamily(family) || !QFontDatabase::isFixedPitch(family)) continue;
		// Not the emoji and symbol fonts, nor the icon font the widgets bring along.
		if (!QFontDatabase::writingSystems(family).contains(QFontDatabase::Latin) || family.startsWith("DCommon")) continue;
		families << family;
	}
	return families;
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
