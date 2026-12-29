#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

// The script behind the `dconsole` command, with small scripts in place of the app and notify-send.
class TstLauncher: public QObject {
	Q_OBJECT

	struct Result {
		int code = -1;
		QByteArray output;
		QString notification; // the last argument of notify-send
		QStringList leftovers;
	};

	static void writeScript(const QString& path, const QByteArray& body) {
		QFile::remove(path);
		QFile f(path);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write("#!/bin/sh\n" + body + "\n");
		f.close();
		QVERIFY(f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
	}

	static Result run(const QByteArray& app, const QStringList& args = {}) {
		QTemporaryDir dir;
		QDir(dir.path()).mkdir("run");
		const QString program = QFileInfo(DUX_CONSOLE_TEST_LAUNCHER).path() + "/program";
		if (app.isEmpty()) QFile::remove(program);
		else writeScript(program, app);
		writeScript(dir.filePath("notify-send"), "for a in \"$@\"; do :; done; printf %s \"$a\" > '" + dir.filePath("sent").toUtf8() + "'");

		auto env = QProcessEnvironment::systemEnvironment();
		env.insert("PATH", dir.path() + ':' + env.value("PATH"));
		env.insert("XDG_RUNTIME_DIR", dir.filePath("run"));
		QProcess p;
		p.setProcessEnvironment(env);
		p.setProcessChannelMode(QProcess::MergedChannels);
		p.start(DUX_CONSOLE_TEST_LAUNCHER, args);
		Result r;
		if (!p.waitForFinished(5000)) return r;
		r.code = p.exitCode();
		r.output = p.readAll();
		QFile sent(dir.filePath("sent"));
		if (sent.open(QIODevice::ReadOnly)) r.notification = QString::fromUtf8(sent.readAll());
		r.leftovers = QDir(dir.filePath("run")).entryList(QDir::Files);
		return r;
	}

private slots:
	void saysNothingWhenAllIsWell() {
		const auto r = run("echo ' WARN: harmless'; exit 0");
		QCOMPARE(r.code, 0);
		QCOMPARE(r.notification, QString());
		QCOMPARE(r.output, QByteArray(" WARN: harmless\n")); // still reaches the journal
		QCOMPARE(r.leftovers, QStringList());
	}

	void showsTheReasonOfAFailedStart() {
		const auto r = run("echo 'app: error while loading shared libraries: libx.so.1: cannot open' >&2; exit 127");
		QCOMPARE(r.code, 127);
		QCOMPARE(r.notification, QString("app: error while loading shared libraries: libx.so.1: cannot open"));
		QCOMPARE(r.leftovers, QStringList());
	}

	void showsTheLastTwoLinesWithoutColors() {
		const auto r = run("printf 'first\\n\\033[31m ERROR\\033[0m: Failed to load\\n\\033[31m ERROR\\033[0m:   caused by X\\n\\n'; exit 255");
		QCOMPARE(r.code, 255);
		QCOMPARE(r.notification, QString("Failed to load\ncaused by X"));
	}

	void reportsAMissingProgram() {
		const auto r = run({});
		QCOMPARE(r.code, 127);
		QVERIFY2(r.notification.contains("program"), qPrintable(r.notification));
	}

	void reportsCrashes() {
		const auto r = run("kill -SEGV $$");
		QCOMPARE(r.code, 139);
		QCOMPARE(r.notification, QString("It crashed (signal 11)."));
	}

	void failsWithoutAnyOutput() { QCOMPARE(run("exit 3").notification, QString("Exit code 3")); }

	void staysQuietWhenEndedFromOutside_data() {
		QTest::addColumn<QByteArray>("signal");
		for (const char* s: {"HUP", "INT", "KILL", "TERM"}) QTest::newRow(s) << QByteArray(s);
	}
	void staysQuietWhenEndedFromOutside() {
		QFETCH(QByteArray, signal);
		QCOMPARE(run("echo text; kill -" + signal + " $$").notification, QString());
	}

	void passesArgumentsOn() {
		const auto r = run("printf '<%s>' \"$@\"", {"-e", "sh", "-c", "echo 'a  b' \"$x\""});
		QCOMPARE(r.output, QByteArray("<-e><sh><-c><echo 'a  b' \"$x\">"));
	}

	// For scripts: answers and exit codes as they are.
	void controlCommandsAreNotReported() {
		const auto r = run("echo '{\"ok\":false}'; exit 1", {"ctl", "focus-tab", "9"});
		QCOMPARE(r.code, 1);
		QCOMPARE(r.output, QByteArray("{\"ok\":false}\n"));
		QCOMPARE(r.notification, QString());
	}
};

QTEST_GUILESS_MAIN(TstLauncher)
#include "tst_launcher.moc"
