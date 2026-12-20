#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include "launchoptions.hpp"

using Mode = LaunchOptions::Mode;

class TstLaunchOptions: public QObject {
	Q_OBJECT

	static LaunchOptions parse(const QStringList& args) { return LaunchOptions::parse(args, "/home/me"); }

private slots:
	void plainStartIsAWindow() {
		const auto o = parse({});
		QCOMPARE(o.mode, Mode::Window);
		QVERIFY(o.error.isEmpty());
		QVERIFY(o.command.isEmpty());
	}

	void everythingAfterDashEBelongsToTheCommand() {
		const auto o = parse({"--title", "Logs", "-e", "tail", "-f", "--title", "x.log"});
		QCOMPARE(o.mode, Mode::Window);
		QCOMPARE(o.command, QStringList({"tail", "-f", "--title", "x.log"}));
		QCOMPARE(o.title, QString("Logs"));
	}

	void dashEWithoutACommandIsAnError() {
		QVERIFY(!parse({"-e"}).error.isEmpty());
	}

	void workingDirectoryInBothSpellingsAndRelative() {
		QCOMPARE(parse({"--working-directory", "/tmp"}).workingDirectory, QString("/tmp"));
		QCOMPARE(parse({"--working-directory=/srv/x"}).workingDirectory, QString("/srv/x"));
		QCOMPARE(parse({"--working-directory", "code"}).workingDirectory, QString("/home/me/code"));
		QCOMPARE(parse({"--title=A B"}).title, QString("A B"));
		QVERIFY(!parse({"--working-directory"}).error.isEmpty());
	}

	void newTab() {
		const auto o = parse({"--new-tab", "-e", "htop"});
		QCOMPARE(o.mode, Mode::NewTab);
		const auto r = o.request();
		QCOMPARE(r.value("action").toString(), QString("new-tab"));
		QCOMPARE(r.value("command").toArray(), QJsonArray({"htop"}));
		// without a command it opens a shell tab
		const auto shell = parse({"--new-tab", "--working-directory", "/tmp"}).request();
		QVERIFY(!shell.contains("command"));
		QCOMPARE(shell.value("cwd").toString(), QString("/tmp"));
	}

	void unknownOptionsGoToTheRuntimeForAWindow() {
		const auto o = parse({"--log-times", "-e", "ls"});
		QCOMPARE(o.runtimeArgs, QStringList({"--log-times"}));
		QCOMPARE(o.command, QStringList({"ls"}));
	}

	void help() {
		QCOMPARE(parse({"--help"}).mode, Mode::Help);
		QCOMPARE(parse({"-h"}).mode, Mode::Help);
	}

	void controlActions() {
		auto o = parse({"ctl", "list-tabs"});
		QCOMPARE(o.mode, Mode::Control);
		QVERIFY(o.error.isEmpty());
		QCOMPARE(o.request().value("action").toString(), QString("list-tabs"));

		o = parse({"ctl", "focus-tab", "3", "--window", "1234"});
		QVERIFY(o.error.isEmpty());
		QCOMPARE(o.window, 1234);
		QCOMPARE(o.request().value("tab").toInt(), 3);

		o = parse({"ctl", "close-tab", "2", "--force"});
		QVERIFY(o.error.isEmpty());
		QVERIFY(o.request().value("force").toBool());

		o = parse({"ctl", "rename-tab", "2", "Build"});
		QCOMPARE(o.request().value("title").toString(), QString("Build"));
		o = parse({"ctl", "rename-tab", "2"});
		QVERIFY(o.error.isEmpty());
		QCOMPARE(o.request().value("title").toString(), QString()); // back to the shell's title

		o = parse({"ctl", "new-tab", "--working-directory", "/tmp", "-e", "make", "-j8"});
		QVERIFY(o.error.isEmpty());
		QCOMPARE(o.request().value("command").toArray(), QJsonArray({"make", "-j8"}));
	}

	void controlErrors() {
		QVERIFY(!parse({"ctl"}).error.isEmpty());
		QVERIFY(!parse({"ctl", "explode"}).error.isEmpty());
		QVERIFY(!parse({"ctl", "focus-tab"}).error.isEmpty());
		QVERIFY(!parse({"ctl", "focus-tab", "abc"}).error.isEmpty());
		QVERIFY(!parse({"ctl", "list-tabs", "5"}).error.isEmpty());
		QVERIFY(!parse({"ctl", "list-tabs", "--bogus"}).error.isEmpty());
		QVERIFY(!parse({"ctl", "focus-tab", "1", "--window", "x"}).error.isEmpty());
	}
};

QTEST_GUILESS_MAIN(TstLaunchOptions)
#include "tst_launchoptions.moc"
