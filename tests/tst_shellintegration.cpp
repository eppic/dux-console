#include <QClipboard>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "terminalitem.hpp"

struct TestItem: TerminalItem {
	void complete() {
		this->classBegin();
		this->componentComplete();
	}
};

// Real shells with a home folder of their own. bash is always there, fish and zsh are skipped if missing.
class TstShellIntegration: public QObject {
	Q_OBJECT

	std::unique_ptr<QTemporaryDir> mHome;

	void write(const QString& name, const QByteArray& text) const {
		QFile f(this->mHome->filePath(name));
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write(text);
	}

	static std::unique_ptr<TestItem> start(const QStringList& arguments, bool integration = true, qreal h = 200) {
		auto t = std::make_unique<TestItem>();
		t->setFontFamily("monospace");
		t->setPaddingX(0);
		t->setPaddingY(0);
		t->setShellIntegration(integration);
		t->setArguments(arguments);
		t->setWorkingDirectory("/tmp");
		t->setSize({640, h});
		t->complete();
		t->start();
		return t;
	}

	static bool atPrompt(TerminalItem* t) { return t->screenText().trimmed().endsWith("READY>"); }

	// Runs a command and waits for the prompt after it.
	static bool run(TerminalItem* t, const QString& command) {
		const auto before = t->screenText();
		t->sendText(command + "\r");
		return QTest::qWaitFor([&] { return t->screenText() != before && atPrompt(t); }, 5000);
	}

	static QString copied(TerminalItem* t) {
		QGuiApplication::clipboard()->setText("nothing");
		t->copyLastOutput();
		return QGuiApplication::clipboard()->text();
	}

	static void shells() {
		QTest::addColumn<QString>("shell");
		for (const char* s: {"bash", "zsh", "fish"}) QTest::newRow(s) << QString(s);
	}

private slots:
	void initTestCase() {
		TerminalItem::setShellIntegrationDir(DUX_CONSOLE_TEST_INTEGRATION);
		qunsetenv("ZDOTDIR");
		qunsetenv("PROMPT_COMMAND");
		qunsetenv("XDG_CONFIG_HOME");
	}

	// Prompts of two lines, set anew before every prompt as Starship does it.
	void init() {
		this->mHome = std::make_unique<QTemporaryDir>();
		qputenv("HOME", this->mHome->path().toUtf8());
		QDir(this->mHome->path()).mkpath(".config/fish");
		this->write(".bashrc", "echo greeting\nmine() { last=$?; PS1='folder\\nREADY> '; }\nPROMPT_COMMAND=mine\n");
		this->write(".zshenv", "ENV_LOADED=yes\nreturn\n");
		this->write(".zshrc", "echo greeting\nmine() { last=$?; PS1=$'folder\\nREADY> '; }\nprecmd_functions+=(mine)\n");
		this->write(".config/fish/config.fish", "echo greeting\nfunction fish_prompt; set -g last $status; echo folder; echo -n 'READY> '; end\nfunction fish_greeting; end\n");
	}

	void copiesTheLastOutput_data() { shells(); }
	void copiesTheLastOutput() {
		QFETCH(QString, shell);
		const auto path = QStandardPaths::findExecutable(shell);
		if (path.isEmpty()) QSKIP("not installed");
		auto t = start({path});
		QTRY_VERIFY_WITH_TIMEOUT(atPrompt(t.get()), 5000);
		QVERIFY(t->screenText().contains("greeting")); // the user's own file was loaded
		QVERIFY(!t->hasLastOutput()); // a greeting is not the output of a command

		QVERIFY(run(t.get(), "echo one; echo; echo two"));
		QVERIFY(t->hasLastOutput());
		QCOMPARE(copied(t.get()), QString("one\n\ntwo"));

		QVERIFY(run(t.get(), "printf 'no newline'"));
		QCOMPARE(copied(t.get()), QString("no newline"));

		// Longer than the screen.
		QStringList lines;
		for (int i = 1; i <= 300; i++) lines << QString::number(i);
		QVERIFY(run(t.get(), "seq 1 300"));
		QCOMPARE(copied(t.get()), lines.join('\n'));

		// One that prints nothing leaves the one before it.
		QVERIFY(run(t.get(), "true"));
		QCOMPARE(copied(t.get()), lines.join('\n'));

		// Typed text is no output, neither is that of a command that still runs.
		t->sendText("echo typed");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("echo typed"), 3000);
		QCOMPARE(copied(t.get()), lines.join('\n'));
		t->sendText("; sleep 30\r");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("\ntyped"), 3000);
		QCOMPARE(copied(t.get()), lines.join('\n'));
		t->sendText("\x03");
	}

	void jumpsBetweenPrompts_data() { shells(); }
	void jumpsBetweenPrompts() {
		QFETCH(QString, shell);
		const auto path = QStandardPaths::findExecutable(shell);
		if (path.isEmpty()) QSKIP("not installed");
		auto t = start({path});
		QTRY_VERIFY_WITH_TIMEOUT(atPrompt(t.get()), 5000);
		QVERIFY(run(t.get(), "seq 1 100"));
		QVERIFY(run(t.get(), "seq 1 200"));
		QCOMPARE(t->scrollOffset(), 0);

		t->jumpToPrompt(-1);
		const int second = t->scrollOffset();
		QVERIFY2(second > 150 && second <= 203, qPrintable(QString::number(second)));
		t->jumpToPrompt(-1);
		const int first = t->scrollOffset();
		QVERIFY2(first - second >= 100 && first - second <= 104, qPrintable(QString::number(first - second)));
		t->jumpToPrompt(-1);
		QCOMPARE(t->scrollOffset(), first); // no older one

		t->jumpToPrompt(1);
		QCOMPARE(t->scrollOffset(), second);
		t->jumpToPrompt(1);
		QCOMPARE(t->scrollOffset(), 0);
	}

	void tellsWhenACommandEnds_data() { shells(); }
	void tellsWhenACommandEnds() {
		QFETCH(QString, shell);
		const auto path = QStandardPaths::findExecutable(shell);
		if (path.isEmpty()) QSKIP("not installed");
		auto t = start({path});
		QSignalSpy finished(t.get(), &TerminalItem::commandFinished);
		QTRY_VERIFY_WITH_TIMEOUT(atPrompt(t.get()), 5000);
		QCOMPARE(finished.count(), 0); // the start of the shell is no command

		QVERIFY(run(t.get(), "sh -c 'sleep 0.6; exit 3'"));
		QTRY_COMPARE(finished.count(), 1);
		QCOMPARE(finished[0][0].toString(), QString("sh -c 'sleep 0.6; exit 3'"));
		QCOMPARE(finished[0][1].toInt(), 3);
		const auto seconds = finished[0][2].toReal();
		QVERIFY2(seconds >= 0.5 && seconds < 4, qPrintable(QString::number(seconds)));

		// Longer than a row, and at a prompt that was drawn again for a new window size.
		t->setSize({560, 200});
		QTest::qWait(300);
		const auto longer = "echo " + QString("wörd ").repeated(30) + "end";
		QVERIFY(run(t.get(), longer));
		QTRY_COMPARE(finished.count(), 2);
		QCOMPARE(finished[1][0].toString(), longer);
		QCOMPARE(finished[1][1].toInt(), 0);

		// Enter at an empty prompt runs nothing.
		t->sendText("\r");
		QTest::qWait(300);
		for (int i = 2; i < finished.count(); i++) QVERIFY(finished[i][2].toReal() < 0.3);
	}

	// The marks must not hide the exit code from the prompt, nor the user's files from the shell.
	void leavesTheShellAsItIs_data() { shells(); }
	void leavesTheShellAsItIs() {
		QFETCH(QString, shell);
		const auto path = QStandardPaths::findExecutable(shell);
		if (path.isEmpty()) QSKIP("not installed");
		auto t = start({path}, true, 600);
		QTRY_VERIFY_WITH_TIMEOUT(atPrompt(t.get()), 5000);
		QVERIFY(run(t.get(), "sh -c 'exit 7'"));
		QVERIFY(run(t.get(), "echo code $last"));
		QCOMPARE(copied(t.get()), QString("code 7"));
		QVERIFY(run(t.get(), "echo \"[$ZDOTDIR$DUX_CONSOLE_ZDOTDIR$ENV_LOADED]\""));
		QCOMPARE(copied(t.get()), shell == "zsh" ? QString("[yes]") : QString("[]"));

		// A narrower window: both lines of the prompt stay.
		const auto prompts = t->screenText().count("READY>");
		t->setSize({400, 600});
		QTest::qWait(300);
		QCOMPARE(t->screenText().count("READY>"), prompts);
		QVERIFY(t->screenText().trimmed().endsWith("folder\nREADY>"));
	}

	void zshKeepsAZdotdir() {
		const auto path = QStandardPaths::findExecutable("zsh");
		if (path.isEmpty()) QSKIP("not installed");
		QDir(this->mHome->path()).mkdir("dots");
		this->write("dots/.zshrc", "PS1='READY> '\n");
		const auto dots = this->mHome->filePath("dots");
		qputenv("ZDOTDIR", dots.toUtf8());
		auto t = start({path});
		qunsetenv("ZDOTDIR");
		QTRY_VERIFY_WITH_TIMEOUT(atPrompt(t.get()), 5000);
		QVERIFY(!t->screenText().contains("greeting"));
		QVERIFY(run(t.get(), "echo $ZDOTDIR"));
		QCOMPARE(copied(t.get()), dots);
	}

	// Switched off, and for a shell with options of its own: nothing is marked.
	void canBeOff_data() {
		QTest::addColumn<bool>("integration");
		QTest::addColumn<QStringList>("options");
		QTest::newRow("setting") << false << QStringList {};
		QTest::newRow("options") << true << QStringList {"-i"};
	}
	void canBeOff() {
		QFETCH(bool, integration);
		QFETCH(QStringList, options);
		auto t = start(QStringList {QStandardPaths::findExecutable("bash")} + options, integration);
		QTRY_VERIFY_WITH_TIMEOUT(atPrompt(t.get()), 5000);
		QVERIFY(run(t.get(), "seq 1 100"));
		QVERIFY(!t->hasLastOutput());
		QCOMPARE(copied(t.get()), QString("nothing"));
		t->jumpToPrompt(-1);
		QCOMPARE(t->scrollOffset(), 0);
	}
};

QTEST_MAIN(TstShellIntegration)
#include "tst_shellintegration.moc"
