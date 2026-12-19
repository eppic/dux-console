#include <QDir>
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

	void defaultPathIsStarchConsole() {
		QVERIFY(ConsoleSettings::defaultPath().endsWith("/starch-console/settings.json"));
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
