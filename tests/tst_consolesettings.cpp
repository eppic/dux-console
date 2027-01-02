#include <QKeySequence>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaProperty>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "consolesettings.hpp"

static void write(const QString& path, const QByteArray& data) {
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile f(path);
	QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
	f.write(data);
}

static QByteArray read(const QString& path) {
	QFile f(path);
	return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

class TstConsoleSettings: public QObject {
	Q_OBJECT

private slots:
	void defaultsWhenFileMissing() {
		ConsoleSettings s;
		s.load("/nonexistent/dir/settings.json");
		QVERIFY(s.fontFamily().isEmpty());
		QCOMPARE(s.fontSize(), 12.0);
		QCOMPARE(s.cursorStyle(), QString("block"));
		QVERIFY(s.cursorBlink());
		QCOMPARE(s.scrollbackLines(), 10000);
		QCOMPARE(s.paddingX(), 6);
		QCOMPARE(s.paddingY(), 6);
		QVERIFY(s.command().isEmpty());
	}

	void defaultPathIsInTheDuxFolder() {
		QVERIFY(ConsoleSettings::defaultPath().endsWith("/dux/console/settings.json"));
	}

	void readsAllKeys() {
		QTemporaryDir dir;
		const auto p = dir.filePath("settings.json");
		write(p, R"({
			"fontFamily": "Iosevka", "fontSize": 14.5, "cursorStyle": "bar", "cursorBlink": false,
			"scrollbackLines": 500, "paddingX": 2, "paddingY": 9,
			"command": "/bin/fish", "workingDirectory": "~/Projects"
		})");
		ConsoleSettings s;
		s.load(p);
		QCOMPARE(s.fontFamily(), QString("Iosevka"));
		QCOMPARE(s.fontSize(), 14.5);
		QCOMPARE(s.cursorStyle(), QString("bar"));
		QVERIFY(!s.cursorBlink());
		QCOMPARE(s.scrollbackLines(), 500);
		QCOMPARE(s.paddingX(), 2);
		QCOMPARE(s.paddingY(), 9);
		QCOMPARE(s.command(), QString("/bin/fish"));
		QCOMPARE(s.workingDirectory(), QString("~/Projects"));
	}

	void invalidValuesKeepDefaults() {
		ConsoleSettings::Values v;
		QVERIFY(ConsoleSettings::parse(
		    R"({"fontSize": -3, "cursorStyle": "wavy", "cursorBlink": "yes", "paddingX": -1, "scrollbackLines": "many"})",
		    v
		));
		QCOMPARE(v.fontSize, 12.0);
		QCOMPARE(v.cursorStyle, QString("block"));
		QVERIFY(v.cursorBlink);
		QCOMPARE(v.paddingX, 6);
		QCOMPARE(v.scrollbackLines, 10000);
	}

	void tabDefaultsAndValues() {
		ConsoleSettings::Values v;
		QCOMPARE(v.tabBar, QString("multiple"));
		QCOMPARE(v.newTabDirectory, QString("active"));
		QVERIFY(ConsoleSettings::parse(R"({"tabBar": "always", "newTabDirectory": "home"})", v));
		QCOMPARE(v.tabBar, QString("always"));
		QCOMPARE(v.newTabDirectory, QString("home"));
		QVERIFY(ConsoleSettings::parse(R"({"tabBar": "never", "newTabDirectory": 3})", v));
		QCOMPARE(v.tabBar, QString("multiple"));
		QCOMPARE(v.newTabDirectory, QString("active"));
	}

	void confirmCloseModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.confirmClose, QString("running"));
		QVERIFY(ConsoleSettings::parse(R"({"confirmClose": "never"})", v));
		QCOMPARE(v.confirmClose, QString("never"));
		QVERIFY(ConsoleSettings::parse(R"({"confirmClose": "always"})", v));
		QCOMPARE(v.confirmClose, QString("always"));
		QVERIFY(ConsoleSettings::parse(R"({"confirmClose": "sometimes"})", v));
		QCOMPARE(v.confirmClose, QString("running"));
	}

	void scrollbarModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.scrollbar, QString("auto"));
		QVERIFY(ConsoleSettings::parse(R"({"scrollbar": "never"})", v));
		QCOMPARE(v.scrollbar, QString("never"));
		QVERIFY(ConsoleSettings::parse(R"({"scrollbar": "always"})", v));
		QCOMPARE(v.scrollbar, QString("always"));
		QVERIFY(ConsoleSettings::parse(R"({"scrollbar": "sometimes"})", v));
		QCOMPARE(v.scrollbar, QString("auto"));
	}

	void minimapModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.minimap, QString("search"));
		for (const auto* mode: {"always", "search", "never"}) {
			QVERIFY(ConsoleSettings::parse(QStringLiteral(R"({"minimap": "%1"})").arg(mode).toUtf8(), v));
			QCOMPARE(v.minimap, QString(mode));
		}
		QVERIFY(ConsoleSettings::parse(R"({"minimap": "sometimes"})", v));
		QCOMPARE(v.minimap, QString("search"));
	}

	void findBarPositions() {
		ConsoleSettings::Values v;
		QCOMPARE(v.findBarPosition, QString("topRight"));
		for (const auto* p: {"topLeft", "topCenter", "topRight", "bottomLeft", "bottomCenter", "bottomRight"}) {
			QVERIFY(ConsoleSettings::parse(QStringLiteral(R"({"findBarPosition": "%1"})").arg(p).toUtf8(), v));
			QCOMPARE(v.findBarPosition, QString(p));
		}
		QVERIFY(ConsoleSettings::parse(R"({"findBarPosition": "middleLeft"})", v));
		QCOMPARE(v.findBarPosition, QString("topRight"));
	}

	void allActionModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.allAction, QString("selectAndCopy"));
		QVERIFY(ConsoleSettings::parse(R"({"allAction": "select"})", v));
		QCOMPARE(v.allAction, QString("select"));
		QVERIFY(ConsoleSettings::parse(R"({"allAction": "copy"})", v));
		QCOMPARE(v.allAction, QString("selectAndCopy"));
		QVERIFY(ConsoleSettings::parse(R"({"allAction": "everything"})", v));
		QCOMPARE(v.allAction, QString("selectAndCopy"));
	}

	void zoomSettings() {
		ConsoleSettings::Values v;
		QCOMPARE(v.zoomScope, QString("tab"));
		QVERIFY(v.zoomWheel);
		QVERIFY(v.zoomHint);
		QVERIFY(ConsoleSettings::parse(R"({"zoomScope": "window", "zoomWheel": false, "zoomHint": false})", v));
		QCOMPARE(v.zoomScope, QString("window"));
		QVERIFY(!v.zoomWheel);
		QVERIFY(!v.zoomHint);
		QVERIFY(ConsoleSettings::parse(R"({"zoomScope": "all"})", v));
		QCOMPARE(v.zoomScope, QString("all"));
		QVERIFY(ConsoleSettings::parse(R"({"zoomScope": "app", "zoomWheel": "no", "zoomHint": 0})", v));
		QCOMPARE(v.zoomScope, QString("tab"));
		QVERIFY(v.zoomWheel);
		QVERIFY(v.zoomHint);
	}

	void zoomKeys() {
		const auto k = ConsoleSettings::defaultKeybinds();
		QCOMPARE(k.at("zoomIn"), (QStringList {"Ctrl++", "Ctrl+="}));
		QCOMPARE(k.at("zoomOut"), QStringList {"Ctrl+-"});
		QCOMPARE(k.at("zoomReset"), QStringList {"Ctrl+0"});
		ConsoleSettings::Values v;
		QVERIFY(ConsoleSettings::parse(R"({"keybinds": {"zoomIn": "Ctrl++", "zoomOut": "none"}})", v));
		QCOMPARE(v.keybinds.at("zoomIn"), QStringList {"Ctrl++"});
		QCOMPARE(v.keybinds.at("zoomOut"), QStringList {});
	}

	void tabAndLinkOptions() {
		ConsoleSettings::Values v;
		QVERIFY(v.linkUnderlineAll);
		QCOMPARE(v.newTabPosition, QString("next"));
		QCOMPARE(v.tabSwitch, QString("order"));
		QCOMPARE(v.keybinds.at("fullscreen"), (QStringList {"Ctrl+Return", "F11"}));
		QVERIFY(ConsoleSettings::parse(R"({"linkUnderlineAll": false, "newTabPosition": "end", "tabSwitch": "recent"})", v));
		QVERIFY(!v.linkUnderlineAll);
		QCOMPARE(v.newTabPosition, QString("end"));
		QCOMPARE(v.tabSwitch, QString("recent"));
		QStringList problems;
		QVERIFY(ConsoleSettings::parse(R"({"newTabPosition": "left", "tabSwitch": "mru"})", v, nullptr, &problems));
		QCOMPARE(problems.size(), 2);
		QCOMPARE(v.newTabPosition, QString("next"));
		QCOMPARE(v.tabSwitch, QString("order"));
	}

	void programIcons() {
		ConsoleSettings::Values v;
		QVERIFY(v.programIcons);
		QVERIFY(ConsoleSettings::parse(R"({"programIcons": false})", v));
		QVERIFY(!v.programIcons);
		QVERIFY(v.folderIcons);
	}

	void folderIcons() {
		ConsoleSettings::Values v;
		QVERIFY(v.folderIcons);
		QVERIFY(ConsoleSettings::parse(R"({"folderIcons": false})", v));
		QVERIFY(!v.folderIcons);
	}

	void middleClickModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.middleClick, QString("paste"));
		QVERIFY(ConsoleSettings::parse(R"({"middleClick": "scroll"})", v));
		QCOMPARE(v.middleClick, QString("scroll"));
		QVERIFY(ConsoleSettings::parse(R"({"middleClick": "zoom"})", v));
		QCOMPARE(v.middleClick, QString("paste"));
	}

	void linkClickModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.linkClick, QString("ctrl"));
		for (const auto* mode: {"click", "off", "ctrl"}) {
			QVERIFY(ConsoleSettings::parse(QStringLiteral(R"({"linkClick": "%1"})").arg(mode).toUtf8(), v));
			QCOMPARE(v.linkClick, QString(mode));
		}
		QVERIFY(ConsoleSettings::parse(R"({"linkClick": "alt"})", v));
		QCOMPARE(v.linkClick, QString("ctrl"));
	}

	void copyHintFlag() {
		ConsoleSettings::Values v;
		QVERIFY(v.copyHint);
		QVERIFY(ConsoleSettings::parse(R"({"copyHint": false})", v));
		QVERIFY(!v.copyHint);
	}

	void newTabButtonModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.newTabButton, QString("left"));
		for (const auto* mode: {"right", "off", "left"}) {
			QVERIFY(ConsoleSettings::parse(QStringLiteral(R"({"newTabButton": "%1"})").arg(mode).toUtf8(), v));
			QCOMPARE(v.newTabButton, QString(mode));
		}
		QVERIFY(ConsoleSettings::parse(R"({"newTabButton": "top"})", v));
		QCOMPARE(v.newTabButton, QString("left"));
	}

	void setKeepsTheRestOfTheFile() {
		QTemporaryDir dir;
		const auto p = dir.filePath("settings.json");
		write(p, "{\n    \"mine\": [1, {\"fontSize\": 3}],\n    \"fontSize\" : 11,\n\n    \"bell\": \"off, \\\"}\",\n    \"tabBar\": \"always\"\n}\n");
		ConsoleSettings s;
		s.load(p);
		QSignalSpy spy(&s, &ConsoleSettings::changed);
		QVERIFY(s.set("fontSize", 15));
		QCOMPARE(s.fontSize(), 15.0); // at once
		QCOMPARE(spy.count(), 1);
		QVERIFY(s.set("command", QString("say \"hü\"")));
		QCOMPARE(read(p), QByteArray("{\n    \"mine\": [1, {\"fontSize\": 3}],\n    \"fontSize\" : 15,\n\n    \"bell\": \"off, \\\"}\",\n    \"tabBar\": \"always\",\n    \"command\": \"say \\\"hü\\\"\"\n}\n"));
		QCOMPARE(s.command(), QString("say \"hü\""));
		QVERIFY(s.writeError().isEmpty());
	}

	void setCreatesTheFile() {
		QTemporaryDir dir;
		const auto p = dir.filePath("a/b/settings.json");
		ConsoleSettings s;
		s.load(p);
		QVERIFY(s.set("zoomHint", false));
		QCOMPARE(read(p), QByteArray("{\n  \"zoomHint\": false\n}\n"));
		write(p, "");
		QVERIFY(s.set("fontSize", 12.5));
		QCOMPARE(read(p), QByteArray("{\n  \"fontSize\": 12.5\n}\n"));
		write(p, "{\"a\":1}");
		QVERIFY(s.set("fontSize", 9));
		QCOMPARE(read(p), QByteArray("{\"a\":1, \"fontSize\": 9}"));
	}

	void setRefusesWhatDoesNotFit() {
		QTemporaryDir dir;
		const auto p = dir.filePath("settings.json");
		const QByteArray good = R"({"fontSize": 11, "tabBar": "bogus"})";
		write(p, good);
		ConsoleSettings s;
		s.load(p);
		QVERIFY(!s.set("fontSize", 1000));
		QVERIFY(!s.set("fontSize", QString("big")));
		QVERIFY(!s.set("bell", QString("loud")));
		QVERIFY(!s.set("nothing", 1));
		QCOMPARE(read(p), good);
		QVERIFY(s.set("fontSize", 12)); // a mistake elsewhere does not matter

		const QByteArray broken = "{\n  \"fontSize\": 11\n  \"bell\": \"off\"\n}";
		write(p, broken);
		QVERIFY(!s.set("fontSize", 14));
		QVERIFY(!s.resetAll());
		QVERIFY(s.writeError().startsWith("line 3"));
		QCOMPARE(read(p), broken);
		QTRY_VERIFY_WITH_TIMEOUT(s.fileError().startsWith("line 3"), 3000);
		write(p, good);
		QTRY_VERIFY_WITH_TIMEOUT(s.fileError().isEmpty(), 3000);
	}

	void setFollowsALink() {
		QTemporaryDir dir;
		const auto real = dir.filePath("real.json");
		const auto link = dir.filePath("settings.json");
		write(real, "{}");
		QVERIFY(QFile::link(real, link));
		QVERIFY(QFile::setPermissions(real, QFile::ReadOwner | QFile::WriteOwner));
		ConsoleSettings s;
		s.load(link);
		QVERIFY(s.set("fontSize", 20));
		QVERIFY(QFileInfo(link).isSymLink());
		QVERIFY(read(real).contains("20"));
		QVERIFY(!(QFile::permissions(real) & QFile::ReadOther));
	}

	void appearance() {
		ConsoleSettings::Values v;
		QStringList problems;
		QVERIFY(ConsoleSettings::parse("{}", v));
		QCOMPARE(v.theme, QString("auto"));
		QCOMPARE(v.colorSource, QString("auto"));
		QCOMPARE(v.preset, QString("purple"));
		QVERIFY(!v.alwaysBlack && !v.reduceMotion);
		QCOMPARE(v.minimumContrast, QString("off"));
		QCOMPARE(v.motionDuration, QString("medium"));
		QVERIFY(ConsoleSettings::parse(R"({"theme": "light", "colorSource": "preset", "preset": "coral", "alwaysBlack": true,
		    "motionDuration": "off", "reduceMotion": true})", v, nullptr, &problems));
		QVERIFY(problems.isEmpty());
		QCOMPARE(v.theme, QString("light"));
		QCOMPARE(v.preset, QString("coral"));
		QVERIFY(v.alwaysBlack && v.reduceMotion);
		QCOMPARE(v.motionDuration, QString("off"));
		QCOMPARE(v.opacity, 100);
		QVERIFY(ConsoleSettings::parse(R"({"opacity": 0, "backgroundBlur": true})", v));
		QCOMPARE(v.opacity, 0);
		QVERIFY(v.backgroundBlur);
		QVERIFY(ConsoleSettings::parse(R"({"minimumContrast": "light"})", v));
		QCOMPARE(v.minimumContrast, QString("light"));
		QVERIFY(ConsoleSettings::parse(R"({"theme": "black", "preset": "teal"})", v, nullptr, &problems));
		QCOMPARE(problems.size(), 2);
		QCOMPARE(v.preset, QString("purple"));
	}

	void setKeybindsWritesThemAtOnce() {
		QTemporaryDir dir;
		const auto p = dir.filePath("settings.json");
		write(p, "{\n  \"keybinds\": {\n    \"copy\": \"Ctrl+Shift+C\",\n    \"what\": 1\n  }\n}\n");
		ConsoleSettings s;
		s.load(p);
		QSignalSpy spy(&s, &ConsoleSettings::changed);
		// Moves a key from one action to another.
		QVERIFY(s.setKeybinds({{"copy", QStringList {}}, {"find", QStringList {"Ctrl+Shift+F", "Ctrl+Shift+C"}}}));
		QCOMPARE(spy.count(), 1);
		QCOMPARE(read(p), QByteArray("{\n  \"keybinds\": {\n    \"copy\": \"none\",\n    \"what\": 1,\n    \"find\": [\"Ctrl+Shift+F\", \"Ctrl+Shift+C\"]\n  }\n}\n"));
		QVERIFY(s.keybinds().value("copy").toStringList().isEmpty());
		QVERIFY(s.setKeybinds({{"copy", QStringList {"Ctrl++"}}}));
		QCOMPARE(s.keybinds().value("copy").toStringList(), QStringList {"Ctrl++"});

		const auto before = read(p);
		QVERIFY(!s.setKeybinds({{"bogus", QStringList {"F5"}}}));
		QVERIFY(!s.setKeybinds({{"copy", QStringList {"Strg+X+"}}}));
		QCOMPARE(read(p), before);

		write(p, "{\"keybinds\": 3}");
		QVERIFY(s.setKeybinds({{"copy", QStringList {"F5"}}}));
		QCOMPARE(QJsonDocument::fromJson(read(p)).object().value("keybinds").toObject().value("copy").toString(), QString("F5"));
	}

	void keyTexts_data() {
		QTest::addColumn<int>("key");
		QTest::addColumn<int>("modifiers");
		QTest::addColumn<QString>("text");
		QTest::addColumn<bool>("typing");
		const int ctrl = Qt::ControlModifier, shift = Qt::ShiftModifier, alt = Qt::AltModifier;
		QTest::newRow("letter") << int(Qt::Key_T) << (ctrl | shift) << "Ctrl+Shift+T" << false;
		QTest::newRow("plus") << int(Qt::Key_Plus) << ctrl << "Ctrl++" << false;
		QTest::newRow("comma") << int(Qt::Key_Comma) << ctrl << "Ctrl+," << false;
		QTest::newRow("umlaut") << int(Qt::Key_Odiaeresis) << ctrl << QString::fromUtf8("Ctrl+Ö") << false;
		QTest::newRow("back tab") << int(Qt::Key_Backtab) << (ctrl | shift) << "Ctrl+Shift+Tab" << false;
		QTest::newRow("keypad") << int(Qt::Key_5) << (ctrl | int(Qt::KeypadModifier)) << "Ctrl+5" << false;
		QTest::newRow("page") << int(Qt::Key_PageUp) << alt << "Alt+PgUp" << false;
		QTest::newRow("function key") << int(Qt::Key_F5) << 0 << "F5" << false;
		QTest::newRow("shift insert") << int(Qt::Key_Insert) << shift << "Shift+Ins" << false;
		QTest::newRow("plain letter") << int(Qt::Key_A) << 0 << "A" << true;
		QTest::newRow("shift letter") << int(Qt::Key_A) << shift << "Shift+A" << true;
		QTest::newRow("third level") << int(Qt::Key_At) << int(Qt::GroupSwitchModifier) << "@" << true;
		QTest::newRow("up") << int(Qt::Key_Up) << 0 << "Up" << true;
		QTest::newRow("return") << int(Qt::Key_Return) << shift << "Shift+Return" << true;
		QTest::newRow("only ctrl") << int(Qt::Key_Control) << ctrl << "" << false;
		QTest::newRow("dead key") << int(Qt::Key_Dead_Acute) << ctrl << "" << false;
		QTest::newRow("unknown") << 0 << ctrl << "" << false;
	}
	void keyTexts() {
		QFETCH(int, key);
		QFETCH(int, modifiers);
		QFETCH(QString, text);
		QFETCH(bool, typing);
		QCOMPARE(ConsoleSettings::keyText(key, modifiers), text);
		if (!text.isEmpty()) QCOMPARE(ConsoleSettings::isTypingKey(key, modifiers), typing);
		if (text.isEmpty()) return;
		ConsoleSettings::Values v;
		QVERIFY(ConsoleSettings::parse(QString(R"({"keybinds": {"copy": "%1"}})").arg(text).toUtf8(), v));
		QCOMPARE(v.keybinds.at("copy"), QStringList {text});
	}

	void defaultKeysHaveOneSpellingAndOneAction() {
		QSet<QString> seen;
		for (const auto& [action, keys]: ConsoleSettings::defaultKeybinds()) {
			for (const auto& key: keys) {
				QCOMPARE(QKeySequence::fromString(key).toString(QKeySequence::PortableText), key);
				QVERIFY2(!seen.contains(key), qPrintable(key));
				seen << key;
			}
		}
	}

	void resetAllWritesTheDefaults() {
		QTemporaryDir dir;
		const auto p = dir.filePath("settings.json");
		write(p, "{\n  \"fontSize\": 30,\n  \"mine\": true,\n  \"keybinds\": {\n    \"copy\": \"Ctrl+X\",\n    \"zoomIn\": \"none\",\n    \"toggleMenu\": \"F10\",\n    \"what\": 1\n  }\n}\n");
		ConsoleSettings s;
		s.load(p);
		QVERIFY(s.resetAll());
		QCOMPARE(read(p), QByteArray("{\n  \"fontSize\": 12,\n  \"mine\": true,\n  \"keybinds\": {\n    \"copy\": \"Ctrl+Shift+C\",\n    \"zoomIn\": [\"Ctrl++\", \"Ctrl+=\"],\n    \"toggleMenu\": \"none\",\n    \"what\": 1\n  }\n}\n"));
		QCOMPARE(s.values(), s.defaults());
	}

	// A new setting has to be added to toMap, too.
	void valuesHoldEverySetting() {
		ConsoleSettings s;
		const auto& meta = ConsoleSettings::staticMetaObject;
		for (int i = meta.propertyOffset(); i < meta.propertyCount(); i++) {
			const auto property = meta.property(i);
			const auto name = QString(property.name());
			if (QString(property.notifySignal().name()) != "changed" || name == "keybinds" || name == "values") continue;
			QVERIFY2(s.values().contains(name), property.name());
			QCOMPARE(s.values().value(name), property.read(&s));
			QVERIFY(s.defaults().contains(name));
		}
	}

	void newWindowDirectoryModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.newWindowDirectory, QString("active"));
		QVERIFY(ConsoleSettings::parse(R"({"newWindowDirectory": "home"})", v));
		QCOMPARE(v.newWindowDirectory, QString("home"));
		QVERIFY(ConsoleSettings::parse(R"({"newWindowDirectory": "/tmp"})", v));
		QCOMPARE(v.newWindowDirectory, QString("active"));
	}

	void bellModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.bell, QString("visual"));
		for (const auto* mode: {"sound", "both", "off", "visual"}) {
			QVERIFY(ConsoleSettings::parse(QStringLiteral(R"({"bell": "%1"})").arg(mode).toUtf8(), v));
			QCOMPARE(v.bell, QString(mode));
		}
		QVERIFY(ConsoleSettings::parse(R"({"bell": "loud"})", v));
		QCOMPARE(v.bell, QString("visual"));
	}

	void programClipboardModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.programClipboard, QString("write"));
		for (const auto* mode: {"readWrite", "off", "write"}) {
			QVERIFY(ConsoleSettings::parse(QStringLiteral(R"({"programClipboard": "%1"})").arg(mode).toUtf8(), v));
			QCOMPARE(v.programClipboard, QString(mode));
		}
		QVERIFY(ConsoleSettings::parse(R"({"programClipboard": "read"})", v));
		QCOMPARE(v.programClipboard, QString("write"));
	}

	void shellIntegrationIsOnUnlessSwitchedOff() {
		ConsoleSettings::Values v;
		QVERIFY(v.shellIntegration);
		QVERIFY(ConsoleSettings::parse(R"({"shellIntegration": false})", v));
		QVERIFY(!v.shellIntegration);
	}

	void commandNotifications() {
		ConsoleSettings::Values v;
		QVERIFY(v.programNotify);
		QVERIFY(v.pasteProtection);
		QVERIFY(ConsoleSettings::parse(R"({"pasteProtection": false})", v));
		QVERIFY(!v.pasteProtection);
		QVERIFY(ConsoleSettings::parse(R"({"programNotify": false})", v));
		QVERIFY(!v.programNotify);
		QVERIFY(v.commandNotify);
		QCOMPARE(v.commandNotifyAfter, 5);
		QVERIFY(ConsoleSettings::parse(R"({"commandNotify": false, "commandNotifyAfter": 90})", v));
		QVERIFY(!v.commandNotify);
		QCOMPARE(v.commandNotifyAfter, 90);
		QVERIFY(ConsoleSettings::parse(R"({"commandNotifyAfter": 0})", v));
		QCOMPARE(v.commandNotifyAfter, 5);
	}

	void progressBarIsOnUnlessSwitchedOff() {
		ConsoleSettings::Values v;
		QVERIFY(v.progressBar);
		QVERIFY(ConsoleSettings::parse(R"({"progressBar": false})", v));
		QVERIFY(!v.progressBar);
	}

	void passwordPrompts() {
		ConsoleSettings::Values v;
		QVERIFY(v.passwordLock);
		QVERIFY(v.passwordNotify);
		QVERIFY(ConsoleSettings::parse(R"({"passwordLock": false})", v));
		QVERIFY(!v.passwordLock);
		QVERIFY(v.passwordNotify);
		QVERIFY(ConsoleSettings::parse(R"({"passwordNotify": false})", v));
		QVERIFY(!v.passwordNotify);
	}

	void keepTabOpenModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.keepTabOpen, QString("error"));
		for (const auto* mode: {"always", "never", "error"}) {
			QVERIFY(ConsoleSettings::parse(QStringLiteral(R"({"keepTabOpen": "%1"})").arg(mode).toUtf8(), v));
			QCOMPARE(v.keepTabOpen, QString(mode));
		}
	}

	void scrollbackMemoryLimit() {
		ConsoleSettings::Values v;
		QCOMPARE(v.scrollbackMemory, 200);
		QVERIFY(ConsoleSettings::parse(R"({"scrollbackMemory": 0})", v));
		QCOMPARE(v.scrollbackMemory, 0);
		QStringList problems;
		QVERIFY(ConsoleSettings::parse(R"({"scrollbackMemory": -1})", v, nullptr, &problems));
		QCOMPARE(v.scrollbackMemory, 200);
		QCOMPARE(problems.size(), 1);
	}

	void imageMemoryLimit() {
		ConsoleSettings::Values v;
		QCOMPARE(v.imageMemory, 320);
		QVERIFY(ConsoleSettings::parse(R"({"imageMemory": 0})", v));
		QCOMPARE(v.imageMemory, 0);
		QStringList problems;
		QVERIFY(ConsoleSettings::parse(R"({"imageMemory": 5000})", v, nullptr, &problems));
		QCOMPARE(v.imageMemory, 320);
		QCOMPARE(problems.size(), 1);
	}

	void boxCharacters() {
		ConsoleSettings::Values v;
		QVERIFY(v.drawBoxCharacters);
		QVERIFY(ConsoleSettings::parse(R"({"drawBoxCharacters": false})", v));
		QVERIFY(!v.drawBoxCharacters);
	}

	void ligatures() {
		ConsoleSettings::Values v;
		QVERIFY(v.ligatures);
		QVERIFY(ConsoleSettings::parse(R"({"ligatures": false})", v));
		QVERIFY(!v.ligatures);
	}

	void mouseShiftCaptureModes() {
		ConsoleSettings::Values v;
		QCOMPARE(v.mouseShiftCapture, QString("app"));
		QVERIFY(ConsoleSettings::parse(R"({"mouseShiftCapture": "never"})", v));
		QCOMPARE(v.mouseShiftCapture, QString("never"));
		QStringList problems;
		QVERIFY(ConsoleSettings::parse(R"({"mouseShiftCapture": "always"})", v, nullptr, &problems));
		QCOMPARE(v.mouseShiftCapture, QString("app"));
		QCOMPARE(problems.size(), 1);
	}

	void keybindDefaults() {
		const auto k = ConsoleSettings::defaultKeybinds();
		QCOMPARE(k.at("newTab"), QStringList{"Ctrl+Shift+T"});
		QCOMPARE(k.at("closeTab"), QStringList{"Ctrl+Shift+W"});
		QCOMPARE(k.at("newWindow"), QStringList{"Ctrl+Shift+N"});
		QCOMPARE(k.at("closeWindow"), QStringList{"Ctrl+Shift+Q"});
		QVERIFY(k.at("openFileManager").isEmpty());
		QVERIFY(k.at("toggleMenu").isEmpty());
		QCOMPARE(k.at("openSettings"), QStringList{"Ctrl+,"});
		QVERIFY(k.at("openShortcuts").isEmpty());
		QVERIFY(k.at("nextTab").contains("Ctrl+Tab"));
		QVERIFY(k.at("previousTab").contains("Ctrl+Shift+PgUp"));
		QCOMPARE(k.at("gotoTab1"), QStringList{"Alt+1"});
		QCOMPARE(k.at("gotoTab9"), QStringList{"Alt+9"});
		QCOMPARE(k.at("copy"), QStringList{"Ctrl+Shift+C"});
		QCOMPARE(k.at("allAction"), QStringList{"Ctrl+Shift+A"});
		QVERIFY(k.at("clearScreen").isEmpty());
		QCOMPARE(k.at("find"), QStringList{"Ctrl+Shift+F"});
		QCOMPARE(k.at("findNext"), QStringList{"F3"});
		QCOMPARE(k.at("findPrevious"), QStringList{"Shift+F3"});

		ConsoleSettings::Values v;
		QVERIFY(ConsoleSettings::parse(R"({"keybinds": {"clearScreen": "Ctrl+Shift+K"}})", v));
		QCOMPARE(v.keybinds.at("clearScreen"), QStringList{"Ctrl+Shift+K"});
	}

	void keybindDefaultsAreValidQtSequences() {
		for (const auto& [action, keys]: ConsoleSettings::defaultKeybinds()) {
			for (const auto& key: keys) {
				const auto seq = QKeySequence::fromString(key);
				QVERIFY2(!seq.isEmpty() && seq[0].key() != Qt::Key_unknown, qPrintable(action + QString(": ") + key));
			}
		}
	}

	void keybindLongPageKeyNames() {
		ConsoleSettings::Values v;
		QVERIFY(ConsoleSettings::parse(R"({"keybinds": {"nextTab": "ctrl+shift+PageDown"}})", v));
		QCOMPARE(v.keybinds.at("nextTab"), QStringList{"Ctrl+Shift+PgDown"}); // one spelling
	}

	void keybindOverrides() {
		ConsoleSettings::Values v;
		QVERIFY(ConsoleSettings::parse(R"({"keybinds": {
			"newTab": "Ctrl+T",
			"closeTab": ["Ctrl+W", "Ctrl+Q"],
			"nextTab": [],
			"previousTab": "",
			"copy": "none",
			"paste": "NotAKey+++",
			"bogusAction": "Ctrl+B"
		}})", v));
		QCOMPARE(v.keybinds.at("newTab"), QStringList{"Ctrl+T"});
		QCOMPARE(v.keybinds.at("closeTab"), (QStringList{"Ctrl+W", "Ctrl+Q"}));
		QCOMPARE(v.keybinds.at("nextTab"), (QStringList{"Ctrl+Tab", "Ctrl+Shift+PgDown"})); // empty: default
		QCOMPARE(v.keybinds.at("previousTab"), (QStringList{"Ctrl+Shift+Tab", "Ctrl+Shift+PgUp"}));
		QVERIFY(v.keybinds.at("copy").isEmpty()); // "none": off
		QCOMPARE(v.keybinds.at("paste"), QStringList{"Ctrl+Shift+V"}); // invalid -> default stays
		QVERIFY(v.keybinds.find("bogusAction") == v.keybinds.end());
		QCOMPARE(v.keybinds.at("gotoTab3"), QStringList{"Alt+3"}); // untouched
	}

	// What the bar in the window shows: where, and why.
	void listsProblems() {
		ConsoleSettings::Values v;
		QStringList problems;
		const QByteArray json = R"({
  "fontSize": "big",
  "zoomScope": "app",
  "cursorBlink": 1,
  "paddingX": 5000,
  "zoomscope": "window",
  "allAction": "select",
  "keybinds": {
    "copy": "Strg+X+",
    "zoomin": "Ctrl+I"
  }
})";
		QVERIFY(ConsoleSettings::parse(json, v, nullptr, &problems));
		QCOMPARE(problems, (QStringList {
		    "line 2: fontSize: not a number",
		    "line 3: zoomScope: unknown value \"app\"",
		    "line 4: cursorBlink: not true or false",
		    "line 5: paddingX: 5000 is outside 0 to 1000",
		    "line 6: zoomscope: unknown setting",
		    "line 9: keybinds.copy: invalid key \"Strg+X+\"",
		    "line 10: keybinds.zoomin: unknown action",
		}));
		QCOMPARE(v.fontSize, 12.0);
		QCOMPARE(v.zoomScope, QString("tab"));
		QCOMPARE(v.keybinds.at("copy"), QStringList {"Ctrl+Shift+C"});
	}

	void emptyMeansDefault() {
		ConsoleSettings::Values v;
		QStringList problems;
		QVERIFY(ConsoleSettings::parse(R"({"zoomScope": "", "cursorStyle": " ", "fontFamily": "", "keybinds": {"find": "", "copy": []}})", v, nullptr, &problems));
		QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
		QCOMPARE(v.zoomScope, QString("tab"));
		QCOMPARE(v.keybinds.at("find"), QStringList {"Ctrl+Shift+F"});
		QCOMPARE(v.keybinds.at("copy"), QStringList {"Ctrl+Shift+C"});
	}

	void brokenFileKeepsTheLastSettingsAndSaysWhere() {
		QTemporaryDir dir;
		const auto path = dir.filePath("settings.json");
		auto write = [&](const QByteArray& data) {
			QFile f(path);
			QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
			f.write(data);
		};
		write(R"({"fontSize": 15})");
		ConsoleSettings s;
		s.load(path);
		QCOMPARE(s.fontSize(), 15.0);
		QVERIFY(s.problems().isEmpty());

		write("{\n  \"fontSize\": 16\n  \"tabBar\": \"always\"\n}");
		QTRY_VERIFY_WITH_TIMEOUT(!s.problems().isEmpty(), 3000);
		QCOMPARE(s.fontSize(), 15.0);
		QVERIFY2(s.problems().first().startsWith("line 3, column "), qPrintable(s.problems().first()));

		write(R"({"fontSize": 16})");
		QTRY_VERIFY_WITH_TIMEOUT(s.problems().isEmpty(), 3000);
		QCOMPARE(s.fontSize(), 16.0);
	}

	void keybindsReachQml() {
		ConsoleSettings s;
		s.load("/nonexistent/settings.json");
		const auto m = s.keybinds();
		QCOMPARE(m.value("newTab").toStringList(), QStringList{"Ctrl+Shift+T"});
		QVERIFY(m.contains("gotoTab5"));
	}

	void commentsAndTrailingCommasAreInvalidJson() {
		ConsoleSettings::Values v;
		QString error;
		QVERIFY(!ConsoleSettings::parse("{\n  \"fontSize\": 12 // size\n}", v, &error));
		QVERIFY2(error.contains("line 2"), qPrintable(error));
		QVERIFY(!ConsoleSettings::parse("{\"fontSize\": 12,}", v));
		QVERIFY(ConsoleSettings::parse("{\"fontFamily\": \"Mono // x\"}", v));
		QCOMPARE(v.fontFamily, QString("Mono // x"));
	}

	void errorMessageNamesTheLine() {
		ConsoleSettings::Values v;
		QString error;
		QVERIFY(!ConsoleSettings::parse("{\n  \"fontSize\": 12,\n  oops\n}", v, &error));
		QVERIFY2(error.contains("line 3"), qPrintable(error));
		QVERIFY(!ConsoleSettings::parse("[1]", v, &error));
		QVERIFY(error.contains("object"));
	}

	void rejectsBrokenJson() {
		ConsoleSettings::Values v;
		v.fontSize = 99;
		QVERIFY(!ConsoleSettings::parse("{ not json", v));
		QVERIFY(!ConsoleSettings::parse("[1,2]", v));
		QCOMPARE(v.fontSize, 99.0); // untouched
	}

	void brokenFileKeepsRunningValues() {
		QTemporaryDir dir;
		const auto p = dir.filePath("settings.json");
		write(p, R"({"fontSize": 18})");
		ConsoleSettings s;
		s.load(p);
		QCOMPARE(s.fontSize(), 18.0);
		write(p, "{ half saved");
		QTest::qWait(500);
		QCOMPARE(s.fontSize(), 18.0);
	}

	void reloadsOnChange() {
		QTemporaryDir dir;
		const auto p = dir.filePath("settings.json");
		write(p, R"({"fontSize": 11})");
		ConsoleSettings s;
		s.load(p);
		QSignalSpy spy(&s, &ConsoleSettings::changed);
		write(p, R"({"fontSize": 16})");
		QVERIFY(spy.wait(3000));
		QCOMPARE(s.fontSize(), 16.0);
	}

	void picksUpFileCreatedLater() {
		QTemporaryDir dir;
		const auto p = dir.filePath("sub/settings.json"); // folder does not exist yet
		ConsoleSettings s;
		s.load(p);
		QSignalSpy spy(&s, &ConsoleSettings::changed);
		write(p, R"({"fontSize": 20})");
		QVERIFY(spy.wait(3000) || s.fontSize() == 20.0);
		QTRY_COMPARE_WITH_TIMEOUT(s.fontSize(), 20.0, 3000);
	}

	void removedKeyReturnsToDefault() {
		QTemporaryDir dir;
		const auto p = dir.filePath("settings.json");
		write(p, R"({"fontSize": 16})");
		ConsoleSettings s;
		s.load(p);
		write(p, "{}");
		QTRY_COMPARE_WITH_TIMEOUT(s.fontSize(), 12.0, 3000);
	}
};

QTEST_MAIN(TstConsoleSettings)
#include "tst_consolesettings.moc"
