#include <QBuffer>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QQuickWindow>
#include <QWheelEvent>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include "terminalitem.hpp"

// Stands in for the browser: links the terminal opens land here.
class UrlCatcher: public QObject {
	Q_OBJECT

public:
	explicit UrlCatcher(const QStringList& schemes): mSchemes(schemes) {
		for (const auto& scheme: schemes) QDesktopServices::setUrlHandler(scheme, this, "open");
	}
	~UrlCatcher() override {
		for (const auto& scheme: this->mSchemes) QDesktopServices::unsetUrlHandler(scheme);
	}
	Q_DISABLE_COPY_MOVE(UrlCatcher)

	QList<QUrl> urls;

public slots:
	void open(const QUrl& url) { this->urls << url; }

private:
	QStringList mSchemes;
};

// Lets the test drive the QML construction steps by hand.
struct TestItem: TerminalItem {
	using TerminalItem::imagesPainted;
	using TerminalItem::writeToTerminal;

	void complete() {
		this->classBegin();
		this->componentComplete();
	}
};

class TstTerminalItem: public QObject {
	Q_OBJECT

	static std::unique_ptr<TestItem> make(const QString& shellCommand, qreal w = 640, qreal h = 320) {
		auto item = std::make_unique<TestItem>();
		item->setFontFamily("monospace");
		item->setPaddingX(0);
		item->setPaddingY(0);
		item->setArguments({"/bin/sh", "-c", shellCommand}); // exactly as written, no quoting rules
		item->setWorkingDirectory("/tmp");
		item->setSize({w, h});
		item->complete();
		item->start(); // no window to wait for
		return item;
	}

	// Center of a cell, in item coordinates.
	static QPointF cellCenter(TerminalItem* t, int col, int row) {
		return {(col + 0.5) * t->cellWidth(), (row + 0.5) * t->cellHeight()};
	}

	static void key(TerminalItem* t, int k, Qt::KeyboardModifiers mods = Qt::NoModifier, const QString& text = {}) {
		QKeyEvent press(QEvent::KeyPress, k, mods, text);
		QCoreApplication::sendEvent(t, &press);
	}

	static void mouse(TerminalItem* t, QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::KeyboardModifiers mods = Qt::NoModifier) {
		const Qt::MouseButtons held = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(button);
		QMouseEvent e(type, at, at, button, held, mods);
		QCoreApplication::sendEvent(t, &e);
	}

	// A point inside a cell: `fx` is how far across it (0 left edge, 1 right edge).
	static QPointF cellAt(TerminalItem* t, int col, int row, qreal fx) {
		return {(col + fx) * t->cellWidth(), (row + 0.5) * t->cellHeight()};
	}

	// What Qt sends for a double click: press, release, press, double click, release.
	static void doubleClick(TerminalItem* t, QPointF at) {
		mouse(t, QEvent::MouseButtonPress, at, Qt::LeftButton);
		mouse(t, QEvent::MouseButtonRelease, at, Qt::LeftButton);
		mouse(t, QEvent::MouseButtonPress, at, Qt::LeftButton);
		mouse(t, QEvent::MouseButtonDblClick, at, Qt::LeftButton);
		mouse(t, QEvent::MouseButtonRelease, at, Qt::LeftButton);
	}

	static void click(TerminalItem* t, QPointF at, Qt::KeyboardModifiers mods = Qt::NoModifier) {
		mouse(t, QEvent::MouseButtonPress, at, Qt::LeftButton, mods);
		mouse(t, QEvent::MouseButtonRelease, at, Qt::LeftButton, mods);
	}

	static void hover(TerminalItem* t, QPointF at, Qt::KeyboardModifiers mods = Qt::NoModifier) {
		QHoverEvent e(QEvent::HoverMove, at, at, at, mods);
		QCoreApplication::sendEvent(t, &e);
	}

	// Center of the cell where `text` starts on the screen (ASCII text only), or (-1, -1).
	static QPointF textAt(TerminalItem* t, const QString& text, int offset = 0) {
		const auto lines = t->screenText().split('\n');
		for (int row = 0; row < lines.size(); row++) {
			const auto col = lines[row].indexOf(text);
			if (col >= 0) return cellCenter(t, static_cast<int>(col) + offset, row);
		}
		return {-1, -1};
	}

	static void wheel(TerminalItem* t, int delta, Qt::KeyboardModifiers mods = Qt::NoModifier) {
		const QPointF at = cellCenter(t, 2, 2);
		QWheelEvent e(at, at, {}, {0, delta}, Qt::NoButton, mods, Qt::NoScrollPhase, false);
		QCoreApplication::sendEvent(t, &e);
	}

	// Runs a program that prints, as hex, the first `count` bytes the terminal sends it.
	static std::unique_ptr<TestItem> byteReader(int count) {
		auto t = make(QStringLiteral("stty raw -echo; printf ready; head -c %1 | od -An -tx1 -v; sleep 3").arg(count), 800, 200);
		for (int i = 0; i < 300 && !t->screenText().contains("ready"); i++) QTest::qWait(10);
		QTest::qWait(100); // stty has run once "ready" shows
		return t;
	}

	static QString hexOnScreen(TerminalItem* t) {
		auto text = t->screenText();
		text.remove("ready");
		return text.simplified();
	}

private slots:
	void gridFollowsSize() {
		auto t = make("sleep 1");
		QVERIFY(t->columns() >= 40);
		QVERIFY(t->rows() >= 10);
		const int cols = t->columns();
		t->setWidth(320);
		QVERIFY(t->columns() < cols);
	}

	void rewrapsLongLinesOnResize() {
		const QString line = "0123456789012345678901234567890123456789012345678901234567890123456789";
		auto t = make("printf '" + line + "\\n'; sleep 3", 800, 320);
		QVERIFY(t->columns() > 70);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains(line), 3000);

		t->setWidth(240); // far fewer columns than the line is long
		QVERIFY(t->columns() < 40);
		QVERIFY(!t->screenText().contains(line));
		QVERIFY(t->screenText().contains("0123456789")); // wrapped, not cut off

		t->setWidth(800);
		QVERIFY(t->screenText().contains(line)); // and joined again
	}

	void showsShellOutputAndColors() {
		auto t = make("printf 'hello \\033[31mred\\033[0m world\\n'; sleep 1");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("hello red world"), 3000);
	}

	void reportsExitCode() {
		auto t = make("exit 7");
		t->setKeepOpen("never");
		QSignalSpy spy(t.get(), &TerminalItem::exited);
		QVERIFY(spy.wait(3000));
		QCOMPARE(spy.first().first().toInt(), 7);
		QVERIFY(!t->running());
	}

	void staysOpenWhenAProgramFails() {
		auto t = make("echo broken; exit 2");
		QSignalSpy exited(t.get(), &TerminalItem::exited);
		QTRY_VERIFY_WITH_TIMEOUT(t->ended(), 3000);
		QCOMPARE(t->endReason(), QString("code"));
		QCOMPARE(t->endNumber(), 2);
		QCOMPARE(t->endedProgram(), QString("sh"));
		QVERIFY(t->screenText().contains("broken"));
		QVERIFY(t->runningCommands().isEmpty());
		QCOMPARE(exited.count(), 0);

		QSignalSpy actions(t.get(), &TerminalItem::endActionsRequested);
		key(t.get(), Qt::Key_Tab, Qt::NoModifier, "\t");
		key(t.get(), Qt::Key_Backtab, Qt::ShiftModifier);
		key(t.get(), Qt::Key_Tab, Qt::ShiftModifier); // some keyboard layouts send this for it
		key(t.get(), Qt::Key_Tab, Qt::ControlModifier);
		QCOMPARE(actions.count(), 3);
		QCOMPARE(actions.at(2).first().toInt(), -1);
		QCOMPARE(actions.at(0).first().toInt(), 1);
		QCOMPARE(actions.at(1).first().toInt(), -1);

		// Only Enter closes it.
		key(t.get(), Qt::Key_A, Qt::NoModifier, "a");
		key(t.get(), Qt::Key_Return, Qt::ShiftModifier, "\r");
		t->sendText("x");
		QCOMPARE(exited.count(), 0);
		key(t.get(), Qt::Key_Return, Qt::NoModifier, "\r");
		QCOMPARE(exited.count(), 1);
		QCOMPARE(exited.first().first().toInt(), 2);
	}

	void saysHowAProgramEnded_data() {
		QTest::addColumn<QStringList>("program");
		QTest::addColumn<QString>("reason");
		QTest::addColumn<int>("number");
		QTest::newRow("crash") << QStringList {"/bin/sh", "-c", "kill -SEGV $$"} << "crash" << 11;
		QTest::newRow("killed") << QStringList {"/bin/sh", "-c", "kill -KILL $$"} << "signal" << 9;
		QTest::newRow("missing") << QStringList {"no-such-program-here"} << "notFound" << 127;
		QTest::newRow("missing path") << QStringList {"./no/such/program"} << "notFound" << 127;
		QTest::newRow("127 of its own") << QStringList {"/bin/sh", "-c", "exit 127"} << "code" << 127;
		QTest::newRow("shell that does not start") << QStringList {"/bin/sh", "--no-such-option"} << "code" << 2;
	}

	void saysHowAProgramEnded() {
		QFETCH(QStringList, program);
		auto t = std::make_unique<TestItem>();
		t->setArguments(program);
		t->setSize({640, 320});
		t->complete();
		t->start();
		QTRY_VERIFY_WITH_TIMEOUT(t->ended(), 3000);
		QTEST(t->endReason(), "reason");
		QTEST(t->endNumber(), "number");
	}

	void closesAfterSuccessCtrlCAndShells() {
		for (const auto& script: {"exit 0", "kill -INT $$"}) {
			auto t = make(script);
			QSignalSpy exited(t.get(), &TerminalItem::exited);
			QTRY_COMPARE_WITH_TIMEOUT(exited.count(), 1, 3000);
			QVERIFY(!t->ended());
		}
		// A shell ends with the code of its last command; that is no failure of the shell.
		auto shell = std::make_unique<TestItem>();
		shell->setArguments({"/bin/sh"});
		shell->setSize({640, 320});
		shell->complete();
		shell->start();
		QSignalSpy exited(shell.get(), &TerminalItem::exited);
		QTest::qWait(600);
		shell->sendText("false; exit\n");
		QTRY_COMPARE_WITH_TIMEOUT(exited.count(), 1, 3000);
		QCOMPARE(exited.first().first().toInt(), 1);
		QVERIFY(!shell->ended());
	}

	void keepsEveryProgramWhenAsked() {
		auto t = make("true");
		t->setKeepOpen("always");
		QTRY_VERIFY_WITH_TIMEOUT(t->ended(), 3000);
		QCOMPARE(t->endReason(), QString("success"));
	}

	void restartsAnEndedProgramOnACleanScreen() {
		// A "crash" in full screen with the mouse, the Kitty keyboard and a scroll region on.
		QTemporaryDir dir;
		const auto flag = dir.filePath("second");
		auto t = make(QStringLiteral("if [ -e %1 ]; then echo again; stty raw -echo; head -c 1 | od -An -tx1; sleep 5; fi; touch %1; "
		                             "printf 'first run\\n\\033[?1049h\\033[?1000h\\033[>1u\\033[2;4r\\033]22;wait\\033\\\\full'; exit 3").arg(flag));
		QTRY_VERIFY_WITH_TIMEOUT(t->ended(), 3000);
		QVERIFY(t->altScreen());
		QCOMPARE(t->cursor().shape(), Qt::IBeamCursor);
		// What it left on does not keep the mouse from selecting.
		const auto at = cellCenter(t.get(), 1, 1);
		mouse(t.get(), QEvent::MouseButtonPress, at, Qt::LeftButton);
		mouse(t.get(), QEvent::MouseMove, at + QPointF(30, 0), Qt::LeftButton);
		mouse(t.get(), QEvent::MouseButtonRelease, at + QPointF(30, 0), Qt::LeftButton);
		QVERIFY(t->hasSelection());

		t->restart();
		QVERIFY(!t->ended());
		QVERIFY(t->running());
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("again"), 3000);
		QVERIFY(!t->altScreen());
		QVERIFY(t->screenText().contains("first run"));
		QTest::qWait(100);
		key(t.get(), Qt::Key_Escape, Qt::NoModifier, "\x1b"); // one byte again, not CSI 27 u
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("1b"), 3000);
		QCOMPARE(t->cursor().shape(), Qt::IBeamCursor);
	}

	void keepsOutputWrittenJustBeforeExit() {
		auto t = make("printf last-words");
		QSignalSpy spy(t.get(), &TerminalItem::exited);
		QVERIFY(spy.wait(3000));
		QVERIFY(t->screenText().contains("last-words"));
	}

	// Output is read and parsed off the UI thread: a busy UI does not hold the program back.
	void readsOutputWhileTheUiIsBusy() {
		auto t = make("seq 1 100000; sleep 3");
		QTRY_VERIFY_WITH_TIMEOUT(t->running(), 1000);
		QThread::msleep(1500); // no events are processed meanwhile
		QVERIFY(t->screenText().contains("100000"));
	}

	void forwardsInputAndEchoes() {
		auto t = make("cat");
		QTRY_VERIFY_WITH_TIMEOUT(t->running(), 1000);
		t->sendText("typed-text\r");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().count("typed-text") >= 2, 3000);
	}

	void setsTitleFromEscape() {
		auto t = make("printf '\\033]0;my title\\007'; sleep 1");
		QSignalSpy spy(t.get(), &TerminalItem::titleChanged);
		QVERIFY(spy.wait(3000) || t->title() == "my title");
		QCOMPARE(t->title(), QString("my title"));
	}

	void keepsScrollbackAndShowsTail() {
		auto t = make("seq 1 200; sleep 1", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("200"), 3000);
		QVERIFY(!t->screenText().contains("\n1\n"));
	}

	void exposesScrollState() {
		auto t = make("seq 1 200; sleep 2", 640, 100);
		QSignalSpy changed(t.get(), &TerminalItem::scrollChanged);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("200"), 3000);
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollbackCount() > 100, 1000);
		QVERIFY(!changed.isEmpty()); // history growth is reported
		QCOMPARE(t->scrollOffset(), 0);
		QVERIFY(!t->altScreen());

		changed.clear();
		t->setScrollOffset(25);
		QCOMPARE(t->scrollOffset(), 25);
		QCOMPARE(changed.count(), 1);
		t->setScrollOffset(100000); // clamped to the history
		QCOMPARE(t->scrollOffset(), t->scrollbackCount());
		t->setScrollOffset(-5);
		QCOMPARE(t->scrollOffset(), 0);
	}

	void altScreenHasNoHistoryScrolling() {
		auto t = make("seq 1 100; printf '\\033[?1049h'; sleep 2", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->altScreen(), 3000);
		QCOMPARE(t->scrollOffset(), 0);
	}

	void selectAllCoversHistoryAndScreen() {
		auto t = make("seq 1 60; sleep 3", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("60"), 3000);
		QVERIFY(!t->hasSelection());
		t->selectAll();
		QVERIFY(t->hasSelection());
		const auto text = t->selectedText();
		QVERIFY(text.startsWith("1\n2\n3\n"));
		QVERIFY(text.endsWith("59\n60")); // no blank rows after the last output
	}

	// Copy All and Select All leave the primary selection alone.
	void copyAllFillsOnlyTheClipboardWithoutMarking() {
		auto t = make("seq 1 60; sleep 3", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("60"), 3000);
		const bool primary = QGuiApplication::clipboard()->supportsSelection();
		if (primary) QGuiApplication::clipboard()->setText("before", QClipboard::Selection);
		t->copyAll();
		QVERIFY(!t->hasSelection());
		const auto text = QGuiApplication::clipboard()->text();
		QVERIFY(text.startsWith("1\n2\n3\n"));
		QVERIFY(text.endsWith("59\n60"));
		t->selectAll();
		QVERIFY(t->hasSelection());
		if (primary) QCOMPARE(QGuiApplication::clipboard()->text(QClipboard::Selection), QString("before"));
	}

	void rightClickAsksForMenu() {
		auto t = make("sleep 2");
		QSignalSpy spy(t.get(), &TerminalItem::contextMenuRequested);
		QMouseEvent press(QEvent::MouseButtonPress, QPointF(30, 40), QPointF(30, 40), Qt::RightButton, Qt::RightButton, Qt::NoModifier);
		QCoreApplication::sendEvent(t.get(), &press);
		QCOMPARE(spy.count(), 1);
		QCOMPARE(spy.first().at(0).toReal(), 30.0);
		QCOMPARE(spy.first().at(1).toReal(), 40.0);
	}

	void clearKeepsTheCursorLineOfARunningProgram() {
		auto t = make("seq 1 100; printf 'keep me'; sleep 3", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("keep me"), 3000);
		QVERIFY(t->scrollbackCount() > 0);
		t->clearScreen();
		QCOMPARE(t->scrollbackCount(), 0);
		QCOMPARE(t->screenText().trimmed(), QString("keep me"));
		QVERIFY(t->screenText().startsWith("keep me")); // moved to the top
	}

	void clearLetsAShellAtItsPromptRedraw() {
		auto t = make("exec bash --norc --noprofile -i", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("$"), 3000);
		t->sendText("seq 1 100\r");
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollbackCount() > 50, 3000);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().trimmed().endsWith("$"), 3000); // back at the prompt
		t->sendText("partial");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("partial"), 3000);

		t->clearScreen();
		QCOMPARE(t->scrollbackCount(), 0);
		// bash clears and redraws its prompt with the typed text, and nothing else.
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().trimmed().endsWith("$ partial") && !t->screenText().contains("100"), 3000);
		QVERIFY(!t->screenText().contains("^L"));
	}

	void runningCommandsFollowTheForeground() {
		auto t = make("exec bash --norc --noprofile -i", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("$"), 3000);
		QCOMPARE(t->runningCommands(), QStringList());
		t->sendText("sleep 30\r");
		QTRY_COMPARE_WITH_TIMEOUT(t->runningCommands(), QStringList {"sleep"}, 3000);
		t->sendText("\x03"); // Ctrl+C
		QTRY_COMPARE_WITH_TIMEOUT(t->runningCommands(), QStringList(), 3000);
	}

	void runningCommandsLeaveBackgroundJobsOut() {
		auto t = make("exec bash --norc --noprofile -i", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("$"), 3000);
		t->sendText("sleep 30 & echo started\r");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("started"), 3000);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().trimmed().endsWith("$"), 3000);
		QCOMPARE(t->runningCommands(), QStringList());
		t->sendText("kill %1\r");
	}

	void runningCommandsCountAProgramThatIsNotAShell() {
		auto t = make("exec sleep 30");
		QTRY_COMPARE_WITH_TIMEOUT(t->runningCommands(), QStringList {"sleep"}, 3000);
	}

	void clearLeavesFullScreenAppsAlone() {
		auto t = make("seq 1 100; printf '\\033[?1049hfull'; sleep 2", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->altScreen(), 3000);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("full"), 3000);
		const int history = t->scrollbackCount();
		t->clearScreen();
		QCOMPARE(t->scrollbackCount(), history);
		QVERIFY(t->screenText().contains("full"));
	}

	void reportsShellWorkingDirectory() {
		auto t = make("cd /usr && sleep 5");
		QTRY_COMPARE_WITH_TIMEOUT(t->currentDirectory(), QString("/usr"), 3000);
	}

	// zsh or bash started by hand in another shell: the folder of the one that is typed in counts.
	void followsAShellInsideTheShell_data() {
		QTest::addColumn<QString>("shell");
		QTest::newRow("bash") << "bash --norc";
		QTest::newRow("bash with a startup file") << "bash --rcfile /dev/null";
		QTest::newRow("zsh") << "zsh -f";
		QTest::newRow("fish") << "fish --no-config";
	}

	void followsAShellInsideTheShell() {
		QFETCH(QString, shell);
		if (QStandardPaths::findExecutable(shell.section(' ', 0, 0)).isEmpty()) QSKIP("not installed");
		auto t = make("cd /usr; set -m; " + shell + "; echo back; sleep 9");
		QTRY_COMPARE_WITH_TIMEOUT(t->directoryName(), QString("usr"), 5000);
		QTest::qWait(1000);
		t->sendText("cd /etc\r");
		QTRY_COMPARE_WITH_TIMEOUT(t->currentDirectory(), QString("/etc"), 5000);
		QTRY_COMPARE_WITH_TIMEOUT(t->place(), QString("system"), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(t->directoryName(), QString("etc"), 3000);
		// While it runs a command, also one that is a script changing its own folder.
		t->sendText("sh -c 'cd /tmp; echo run; sleep 2; :'\r");
		QTRY_VERIFY_WITH_TIMEOUT(t->runningCommands().contains("sleep"), 3000);
		QCOMPARE(t->currentDirectory(), QString("/etc"));
		QTRY_VERIFY_WITH_TIMEOUT(!t->runningCommands().contains("sleep"), 5000);
		t->sendText("exit\r");
		QTRY_COMPARE_WITH_TIMEOUT(t->directoryName(), QString("usr"), 5000);
	}

	// The tab title for shells that set none: the last folder, "~" at home, updated after output.
	void namesTheFolderAfterOutput() {
		auto t = make("cd /usr/share && echo one && sleep 1 && cd && echo two && sleep 1 && cd / && echo three && sleep 5");
		QSignalSpy spy(t.get(), &TerminalItem::directoryNameChanged);
		QTRY_COMPARE_WITH_TIMEOUT(t->directoryName(), QString("share"), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(t->directoryName(), QString("~"), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(t->directoryName(), QString("/"), 3000);
		QCOMPARE(spy.count(), 3);
	}

	void knowsWhatKindOfFolderItIsIn() {
		QTemporaryDir dir;
		auto t = make(QStringLiteral("sleep 1; cd /usr && echo one && sleep 1; cd '%1' && echo two && sleep 1; mkdir .git; echo three; sleep 1; cd; echo four; sleep 5").arg(dir.path()));
		QCOMPARE(t->place(), QString()); // /tmp, before any output
		QTRY_COMPARE_WITH_TIMEOUT(t->place(), QString("system"), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(t->place(), QString(), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(t->place(), QString("repository"), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(t->place(), QString("home"), 3000);
	}

	void knowsWhatKindOfProgramRuns() {
		QTemporaryDir dir;
		// Stand-ins under the names of the programs.
		for (const char* name: {"nvim", "ssh", "other"}) QVERIFY(QFile::copy(QStandardPaths::findExecutable("sleep"), dir.filePath(name)));
		auto t = make(QStringLiteral("cd '%1'; PATH=\"$PWD:$PATH\"; set -m; echo; nvim 2; echo; nvim 0.1; echo; other 1; echo; ssh 2; echo; "
		                             "printf '\\033[?1049h'; other 2; printf '\\033[?1049l'; echo; sleep 9").arg(dir.path()));
		QSignalSpy spy(t.get(), &TerminalItem::programChanged);
		QCOMPARE(t->program(), QString());
		QTRY_COMPARE_WITH_TIMEOUT(t->program(), QString("editor"), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(t->program(), QString(), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(t->program(), QString("remote"), 4000);
		QTRY_COMPARE_WITH_TIMEOUT(t->program(), QString("fullscreen"), 4000);
		QTRY_COMPARE_WITH_TIMEOUT(t->program(), QString(), 4000);
		QVERIFY(spy.count() <= 6);

		// Started right away, without any output.
		auto silent = make("exec '" + dir.filePath("ssh") + "' 5");
		QTRY_COMPARE_WITH_TIMEOUT(silent->program(), QString("remote"), 3000);
	}

	void noDirectoryAfterExit() {
		auto t = make("exit 0");
		QSignalSpy spy(t.get(), &TerminalItem::exited);
		QVERIFY(spy.wait(3000));
		QVERIFY(t->currentDirectory().isEmpty());
	}

	// ---- keyboard ---------------------------------------------------------

	void keysEncodeLikeXterm() {
		auto t = byteReader(29);
		key(t.get(), Qt::Key_A, Qt::NoModifier, "a");              // 61
		key(t.get(), Qt::Key_Return, Qt::NoModifier, "\r");        // 0d
		key(t.get(), Qt::Key_Backspace, Qt::NoModifier, "\x7f");   // 7f
		key(t.get(), Qt::Key_Tab, Qt::NoModifier, "\t");           // 09
		key(t.get(), Qt::Key_C, Qt::ControlModifier, "\x03");      // 03
		key(t.get(), Qt::Key_Up);                                  // 1b 5b 41
		key(t.get(), Qt::Key_Left, Qt::ControlModifier);           // 1b 5b 31 3b 35 44
		key(t.get(), Qt::Key_F1);                                  // 1b 4f 50
		key(t.get(), Qt::Key_X, Qt::AltModifier, "x");             // 1b 78
		key(t.get(), Qt::Key_Escape, Qt::NoModifier, "\x1b");      // 1b
		key(t.get(), Qt::Key_Eacute, Qt::NoModifier, "é");         // c3 a9
		key(t.get(), Qt::Key_Delete);                              // 1b 5b 33 7e
		key(t.get(), Qt::Key_Home);                                // 1b 5b 48
		QTRY_COMPARE_WITH_TIMEOUT(hexOnScreen(t.get()),
		    QString("61 0d 7f 09 03 1b 5b 41 1b 5b 31 3b 35 44 1b 4f 50 1b 78 1b c3 a9 1b 5b 33 7e 1b 5b 48"), 3000);
	}

	void shiftPageKeysScrollHistoryAndTypingReturns() {
		auto t = make("seq 1 200; cat", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollbackCount() > 100, 3000);
		QSignalSpy byUser(t.get(), &TerminalItem::scrolledByUser);
		key(t.get(), Qt::Key_PageUp, Qt::ShiftModifier);
		QVERIFY(t->scrollOffset() > 0);
		QCOMPARE(byUser.count(), 1);
		const int up = t->scrollOffset();
		key(t.get(), Qt::Key_PageUp, Qt::ShiftModifier);
		QVERIFY(t->scrollOffset() > up);
		key(t.get(), Qt::Key_PageDown, Qt::ShiftModifier);
		QCOMPARE(t->scrollOffset(), up);
		key(t.get(), Qt::Key_Z, Qt::NoModifier, "z"); // typing jumps back to the live screen
		QCOMPARE(t->scrollOffset(), 0);
	}

	void kittyKeyboardWhenTheAppAsks() {
		// CSI > 1 u: the app pushes the Kitty "disambiguate" flag.
		auto t = make("printf '\\033[>1u'; stty raw -echo; printf ready; head -c 9 | od -An -tx1 -v; sleep 3", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QTest::qWait(100);
		key(t.get(), Qt::Key_Escape, Qt::NoModifier, "\x1b"); // 1b 5b 32 37 75   (CSI 27 u)
		key(t.get(), Qt::Key_A, Qt::NoModifier, "a");          // 61               (plain text stays plain)
		key(t.get(), Qt::Key_Return, Qt::NoModifier, "\r");   // 0d
		key(t.get(), Qt::Key_Backspace, Qt::NoModifier, "\x7f"); // 7f
		key(t.get(), Qt::Key_Tab, Qt::NoModifier, "\t");      // 09
		QTRY_COMPARE_WITH_TIMEOUT(hexOnScreen(t.get()), QString("1b 5b 32 37 75 61 0d 7f 09"), 3000);
	}

	void reportsFocusWhenTheAppAsks() {
		auto t = make("printf '\\033[?1004h'; stty raw -echo; printf ready; head -c 6 | od -An -tx1 -v; sleep 3", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QTest::qWait(100);
		QFocusEvent in(QEvent::FocusIn);
		QCoreApplication::sendEvent(t.get(), &in);
		QFocusEvent out(QEvent::FocusOut);
		QCoreApplication::sendEvent(t.get(), &out);
		QTRY_COMPARE_WITH_TIMEOUT(hexOnScreen(t.get()), QString("1b 5b 49 1b 5b 4f"), 3000); // CSI I, CSI O
	}

	// ---- mouse -------------------------------------------------------------

	void dragSelectsText() {
		auto t = make("printf 'hello world\\nsecond line\\n'; sleep 3");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("second line"), 3000);
		mouse(t.get(), QEvent::MouseButtonPress, cellCenter(t.get(), 6, 0), Qt::LeftButton);
		// A cell counts once the pointer is past its middle, as in text editors.
		mouse(t.get(), QEvent::MouseMove, cellAt(t.get(), 5, 1, 0.8), Qt::LeftButton);
		mouse(t.get(), QEvent::MouseButtonRelease, cellAt(t.get(), 5, 1, 0.8), Qt::LeftButton);
		QVERIFY(t->hasSelection());
		QCOMPARE(t->selectedText(), QString("world\nsecond"));
		if (QGuiApplication::clipboard()->supportsSelection())
			QCOMPARE(QGuiApplication::clipboard()->text(QClipboard::Selection), QString("world\nsecond"));

		key(t.get(), Qt::Key_A, Qt::NoModifier, "a"); // typing drops the selection
		QVERIFY(!t->hasSelection());
	}

	void doubleClickSelectsWordAndTripleClickTheLine() {
		auto t = make("printf 'alpha beta-gamma delta\\n'; sleep 3");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("delta"), 3000);
		const auto at = cellCenter(t.get(), 8, 0); // inside "beta-gamma"
		doubleClick(t.get(), at);
		QCOMPARE(t->selectedText(), QString("beta-gamma"));
		click(t.get(), at); // the third click
		QCOMPARE(t->selectedText(), QString("alpha beta-gamma delta"));
		if (QGuiApplication::clipboard()->supportsSelection())
			QCOMPARE(QGuiApplication::clipboard()->text(QClipboard::Selection), QString("alpha beta-gamma delta"));
	}

	void doubleClickAndDragSelectsWholeWords() {
		auto t = make("printf 'alpha beta gamma delta\n'; sleep 3");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("delta"), 3000);
		const auto beta = cellCenter(t.get(), 7, 0);
		// Second press of a double click, then dragging before letting go.
		click(t.get(), beta);
		mouse(t.get(), QEvent::MouseButtonPress, beta, Qt::LeftButton);
		mouse(t.get(), QEvent::MouseButtonDblClick, beta, Qt::LeftButton);
		QCOMPARE(t->selectedText(), QString("beta"));
		mouse(t.get(), QEvent::MouseMove, cellCenter(t.get(), 18, 0), Qt::LeftButton); // inside "delta"
		QCOMPARE(t->selectedText(), QString("beta gamma delta"));
		mouse(t.get(), QEvent::MouseMove, cellCenter(t.get(), 1, 0), Qt::LeftButton); // back into "alpha"
		QCOMPARE(t->selectedText(), QString("alpha beta"));
		mouse(t.get(), QEvent::MouseButtonRelease, cellCenter(t.get(), 1, 0), Qt::LeftButton);
		QCOMPARE(t->selectedText(), QString("alpha beta"));
	}

	void tripleClickAndDragSelectsWholeLines() {
		auto t = make("printf 'one\ntwo\nthree\nfour\n'; sleep 3");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("four"), 3000);
		const auto two = cellCenter(t.get(), 1, 1);
		doubleClick(t.get(), two);
		mouse(t.get(), QEvent::MouseButtonPress, two, Qt::LeftButton);
		QCOMPARE(t->selectedText(), QString("two"));
		mouse(t.get(), QEvent::MouseMove, cellCenter(t.get(), 0, 2), Qt::LeftButton);
		mouse(t.get(), QEvent::MouseButtonRelease, cellCenter(t.get(), 0, 2), Qt::LeftButton);
		QCOMPARE(t->selectedText(), QString("two\nthree"));
	}

	void shiftClickExtendsTheSelection() {
		auto t = make("printf 'alpha beta gamma delta\n'; sleep 3");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("delta"), 3000);
		doubleClick(t.get(), cellCenter(t.get(), 7, 0));
		QCOMPARE(t->selectedText(), QString("beta"));
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50); // no third click

		click(t.get(), cellCenter(t.get(), 13, 0), Qt::ShiftModifier); // the "m" of gamma
		QCOMPARE(t->selectedText(), QString("beta gam"));
		click(t.get(), cellCenter(t.get(), 2, 0), Qt::ShiftModifier); // before it: the start moves
		QCOMPARE(t->selectedText(), QString("pha beta gam"));

		// Shift+drag keeps the far end and follows the pointer.
		mouse(t.get(), QEvent::MouseButtonPress, cellCenter(t.get(), 1, 0), Qt::LeftButton, Qt::ShiftModifier);
		mouse(t.get(), QEvent::MouseMove, cellCenter(t.get(), 19, 0), Qt::LeftButton, Qt::ShiftModifier);
		mouse(t.get(), QEvent::MouseButtonRelease, cellCenter(t.get(), 19, 0), Qt::LeftButton, Qt::ShiftModifier);
		QCOMPARE(t->selectedText(), QString("mma del"));

		// Without a selection, Shift+click is an ordinary click.
		key(t.get(), Qt::Key_A, Qt::NoModifier, "a");
		QVERIFY(!t->hasSelection());
		click(t.get(), cellCenter(t.get(), 3, 0), Qt::ShiftModifier);
		QVERIFY(!t->hasSelection());
	}

	void draggingPastTheTopScrollsIntoHistory() {
		auto t = make("seq 1 200; sleep 10", 640, 320);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("200"), 3000);
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollbackCount() > 150, 3000);
		QCOMPARE(t->scrollOffset(), 0);
		const auto startLine = t->screenText().split('\n').value(3);
		const auto start = cellCenter(t.get(), 2, 3);
		mouse(t.get(), QEvent::MouseButtonPress, start, Qt::LeftButton);
		mouse(t.get(), QEvent::MouseMove, QPointF(start.x(), -3 * t->cellHeight()), Qt::LeftButton);
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollOffset() >= 10, 3000);
		const auto above = QPointF(start.x(), -3 * t->cellHeight());
		mouse(t.get(), QEvent::MouseButtonRelease, above, Qt::LeftButton);
		const int offset = t->scrollOffset();
		QTest::qWait(200);
		QCOMPARE(t->scrollOffset(), offset); // stops when the button is let go
		// The selection runs from the top of the view down to where the drag started.
		const auto lines = t->selectedText().split('\n');
		QVERIFY(lines.size() >= 13);
		QVERIFY(!lines.last().isEmpty());
		QVERIFY2(startLine.startsWith(lines.last()), qPrintable(lines.last() + " / " + startLine));
		QCOMPARE(lines.size(), 4 + offset); // three rows above the press, plus every row scrolled in

		// And back down past the bottom.
		mouse(t.get(), QEvent::MouseButtonPress, cellCenter(t.get(), 1, 2), Qt::LeftButton);
		mouse(t.get(), QEvent::MouseMove, QPointF(start.x(), t->height() + 2 * t->cellHeight()), Qt::LeftButton);
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollOffset() == 0, 5000);
		mouse(t.get(), QEvent::MouseButtonRelease, QPointF(start.x(), t->height() + 2 * t->cellHeight()), Qt::LeftButton);
	}

	void appsHearADoubleClickAsTwoClicks() {
		// Two clicks are four SGR reports (press M, release m) of 9 bytes each.
		auto t = make("printf '\033[?1000h\033[?1006h'; stty raw -echo; printf ready; head -c 36 | od -An -c; printf done; sleep 3", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QTest::qWait(100);
		doubleClick(t.get(), cellCenter(t.get(), 2, 3));
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 3000);
		const auto text = t->screenText();
		QCOMPARE(text.count('M'), 2);
		QCOMPARE(text.count('m'), 2);
	}

	void wheelScrollsHistory() {
		auto t = make("seq 1 200; sleep 3", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollbackCount() > 100, 3000);
		QSignalSpy byUser(t.get(), &TerminalItem::scrolledByUser);
		wheel(t.get(), 120);
		QCOMPARE(t->scrollOffset(), 3);
		QCOMPARE(byUser.count(), 1);
		wheel(t.get(), -120);
		QCOMPARE(t->scrollOffset(), 0);
	}

	void mouseGoesToAppsThatAskAndShiftKeepsSelecting() {
		// 1000h: the app wants clicks. 1006h: SGR encoding, readable as text.
		auto t = make("printf '\\033[?1000h\\033[?1006h'; stty raw -echo; printf ready; head -c 9 | od -An -c; sleep 3", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QTest::qWait(100);
		mouse(t.get(), QEvent::MouseButtonPress, cellCenter(t.get(), 2, 3), Qt::LeftButton);
		// SGR press report: ESC [ < 0 ; 3 ; 4 M
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().simplified().contains("033 [ < 0 ; 3 ; 4 M"), 3000);

		QSignalSpy menu(t.get(), &TerminalItem::contextMenuRequested);
		mouse(t.get(), QEvent::MouseButtonPress, cellCenter(t.get(), 2, 3), Qt::RightButton, Qt::ShiftModifier);
		QCOMPARE(menu.count(), 1); // Shift wins the click back from the app
	}

	void appsMayAskForTheMouseWithShift() {
		// XTSHIFTESCAPE (CSI > 1 s): clicks with Shift are the app's as well.
		auto t = make("printf '\\033[?1000h\\033[?1006h\\033[>1s'; printf 'https://example.org/app\\n'; stty raw -echo; printf ready; head -c 9 | od -An -c; sleep 5", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QTest::qWait(100);
		QSignalSpy menu(t.get(), &TerminalItem::contextMenuRequested);

		// "never" keeps them here.
		t->setMouseShiftCapture("never");
		mouse(t.get(), QEvent::MouseButtonPress, cellCenter(t.get(), 2, 3), Qt::RightButton, Qt::ShiftModifier);
		QCOMPARE(menu.count(), 1);
		hover(t.get(), textAt(t.get(), "example"), Qt::ControlModifier | Qt::ShiftModifier);
		QCOMPARE(t->hoveredLink(), QString("https://example.org/app"));

		t->setMouseShiftCapture("app");
		QCOMPARE(t->hoveredLink(), QString()); // a click would go to the app
		mouse(t.get(), QEvent::MouseButtonPress, cellCenter(t.get(), 2, 3), Qt::LeftButton, Qt::ShiftModifier);
		// 4 is Shift: ESC [ < 4 ; 3 ; 4 M
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().simplified().contains("033 [ < 4 ; 3 ; 4 M"), 3000);
		QCOMPARE(menu.count(), 1);
		QVERIFY(!t->hasSelection());
	}

	void ctrlWheelAsksToZoomInsteadOfScrolling() {
		auto t = make("seq 1 100; sleep 3");
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollbackCount() > 50, 3000);
		QSignalSpy spy(t.get(), &TerminalItem::zoomRequested);
		wheel(t.get(), 240, Qt::ControlModifier);
		QCOMPARE(spy.count(), 1);
		QCOMPARE(spy.first().first().toInt(), 2);
		wheel(t.get(), -120, Qt::ControlModifier);
		QCOMPARE(spy.last().first().toInt(), -1);
		QCOMPARE(t->scrollOffset(), 0);

		// Turned off, Ctrl+wheel scrolls like the wheel.
		t->setProperty("zoomWheel", false);
		wheel(t.get(), 120, Qt::ControlModifier);
		QCOMPARE(spy.count(), 2);
		QCOMPARE(t->scrollOffset(), 3);
	}

	void ctrlWheelStaysWithAppsThatTakeTheMouse() {
		auto t = make("printf '\\033[?1000h'; sleep 3");
		QTRY_VERIFY_WITH_TIMEOUT(t->running(), 3000);
		QTest::qWait(200);
		QSignalSpy spy(t.get(), &TerminalItem::zoomRequested);
		wheel(t.get(), 120, Qt::ControlModifier);
		QCOMPARE(spy.count(), 0);
	}

	void wheelGoesToAppsThatAsk() {
		auto t = make("printf '\\033[?1000h\\033[?1006h'; stty raw -echo; printf ready; head -c 10 | od -An -c; sleep 3", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QTest::qWait(100);
		wheel(t.get(), 120);
		// SGR wheel up: ESC [ < 64 ; 3 ; 3 M
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().simplified().contains("033 [ < 6 4 ; 3 ; 3 M"), 3000);
		QCOMPARE(t->scrollOffset(), 0);
	}

	// ---- paste --------------------------------------------------------------

	void pasteIsBracketedWhenTheAppAsks() {
		auto t = make("printf '\\033[?2004h'; stty raw -echo; printf ready; head -c 15 | od -An -tx1 -v; sleep 3", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QTest::qWait(100);
		QGuiApplication::clipboard()->setText("a\nb");
		t->pasteClipboard();
		// ESC[200~ a LF b ESC[201~ : inside the brackets the newline stays as it is (as in Ghostty)
		QTRY_COMPARE_WITH_TIMEOUT(hexOnScreen(t.get()), QString("1b 5b 32 30 30 7e 61 0a 62 1b 5b 32 30 31 7e"), 3000);
	}

	void plainPasteWithoutBrackets() {
		auto t = byteReader(3);
		QGuiApplication::clipboard()->setText("a\nb");
		t->pasteAnyway(QGuiApplication::clipboard()->text());
		QTRY_COMPARE_WITH_TIMEOUT(hexOnScreen(t.get()), QString("61 0d 62"), 3000);
	}

	// ---- notifications of programs ----------------------------------------------

	void programsAskForNotifications() {
		auto t = make("printf '\\033]777;notify;Backup;Größe ok\\a'; sleep 0.3; printf '\\033]9;hello\\033\\\\'; sleep 3");
		QSignalSpy requested(t.get(), &TerminalItem::notificationRequested);
		QTRY_COMPARE_WITH_TIMEOUT(requested.count(), 2, 3000);
		QCOMPARE(requested[0], (QVariantList {"Backup", "Größe ok"}));
		QCOMPARE(requested[1], (QVariantList {"", "hello"}));
	}

	// Many at once: the UI gets few of them, but always the newest.
	void aFloodOfNotificationsKeepsTheNewest() {
		auto t = make("i=0; while [ $i -lt 2000 ]; do i=$((i+1)); printf '\\033]9;number %s\\a' $i; done; printf done; sleep 3");
		QSignalSpy requested(t.get(), &TerminalItem::notificationRequested);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 5000);
		QTRY_VERIFY(!requested.isEmpty() && requested.last()[1].toString() == "number 2000");
	}

	// ---- drag and drop --------------------------------------------------------

	// Drags over a window with the terminal in it and drops there. Returns what the other program
	// is told: the action, or IgnoreAction if it was refused.
	static Qt::DropAction drop(TerminalItem* t, const QMimeData& data, Qt::DropActions actions) {
		QQuickWindow window;
		window.resize(800, 200);
		t->setParentItem(window.contentItem());
		QDragEnterEvent enter(QPointF(20, 20), actions, &data, Qt::LeftButton, Qt::NoModifier);
		QCoreApplication::sendEvent(&window, &enter);
		auto result = Qt::IgnoreAction;
		if (enter.isAccepted()) {
			QDropEvent event(QPointF(20, 20), actions, &data, Qt::LeftButton, Qt::NoModifier);
			QCoreApplication::sendEvent(&window, &event);
			if (event.isAccepted()) result = event.dropAction();
		}
		t->setParentItem(nullptr);
		return result;
	}

	void droppedThingsArePasted_data() {
		QTest::addColumn<QString>("text");
		QTest::addColumn<QList<QUrl>>("urls");
		QTest::addColumn<QString>("typed");
		QTest::newRow("text") << "SUPER" << QList<QUrl> {} << "SUPER";
		QTest::newRow("files") << "ignored" << QList<QUrl> {QUrl::fromLocalFile("/tmp/a b"), QUrl::fromLocalFile("/tmp/c")} << "'/tmp/a b' /tmp/c";
		QTest::newRow("link") << "ignored" << QList<QUrl> {QUrl("https://example.org/a%20b?c=d")} << "https://example.org/a%20b?c=d";
	}
	void droppedThingsArePasted() {
		QFETCH(QString, text);
		QFETCH(QList<QUrl>, urls);
		QFETCH(QString, typed);
		auto t = make("stty -echo; printf ready; read -r line; printf '<%s>' \"$line\"; sleep 3", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QMimeData data;
		data.setText(text);
		if (!urls.isEmpty()) data.setUrls(urls);
		// An editor offers to move its text: it must not lose it.
		QCOMPARE(drop(t.get(), data, Qt::CopyAction | Qt::MoveAction), Qt::CopyAction);
		QTest::qWait(100);
		QVERIFY(!t->screenText().contains("<")); // no Enter came with it
		t->sendText("\r");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("<" + typed + ">"), 3000);
	}

	void riskyPastesAreHeld_data() {
		QTest::addColumn<QString>("text");
		QTest::addColumn<bool>("bracketed");
		QTest::addColumn<bool>("held");
		QTest::newRow("one line") << "echo a" << false << false;
		QTest::newRow("line end") << "echo a\n" << false << true;
		QTest::newRow("carriage return") << "echo a\recho b" << false << true;
		QTest::newRow("lines, bracketed") << "echo a\necho b\n" << true << false;
		QTest::newRow("end of paste") << "a\x1b[201~b" << false << true;
		QTest::newRow("end of paste, bracketed") << "a\x1b[201~b" << true << true;
	}
	void riskyPastesAreHeld() {
		QFETCH(QString, text);
		QFETCH(bool, bracketed);
		QFETCH(bool, held);
		// Tells how many bytes came in, so nothing of the text is run or shown.
		auto t = make(QStringLiteral("stty raw -echo; %1printf ready; dd bs=1000 count=1 2>/dev/null | wc -c | sed 's/.*/<&>/'; sleep 3").arg(bracketed ? "printf '\\033[?2004h'; " : ""), 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QSignalSpy asked(t.get(), &TerminalItem::pasteHeld);
		QGuiApplication::clipboard()->setText(text);
		t->pasteClipboard();
		QMimeData data;
		data.setText(text);
		if (held) {
			drop(t.get(), data, Qt::CopyAction);
			QTRY_COMPARE_WITH_TIMEOUT(asked.count(), 2, 1000);
			QCOMPARE(asked.at(0).at(0).toString(), text);
			QTest::qWait(100);
			QVERIFY(!t->screenText().contains("<")); // nothing went in
			t->pasteAnyway(text);
		}
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains(QStringLiteral("<%1>").arg(text.size() + (bracketed ? 12 : 0))), 3000);
		QCOMPARE(asked.count(), held ? 2 : 0);
	}

	void pasteProtectionCanBeOff() {
		auto t = make("stty -echo; printf ready; read -r a; read -r b; printf '<%s,%s>' \"$a\" \"$b\"; sleep 3", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		t->setProperty("pasteProtection", false);
		QSignalSpy asked(t.get(), &TerminalItem::pasteHeld);
		QGuiApplication::clipboard()->setText("one\r\ntwo\n");
		t->pasteClipboard();
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("<one,two>"), 3000);
		QCOMPARE(asked.count(), 0);
	}

	void dropsThatDoNotFitAreRefused() {
		auto t = make("sleep 3", 800, 200);
		QMimeData text;
		text.setText("x");
		QCOMPARE(drop(t.get(), text, Qt::MoveAction), Qt::IgnoreAction);
		QMimeData other;
		other.setData("application/x-color", "123");
		QCOMPARE(drop(t.get(), other, Qt::CopyAction), Qt::IgnoreAction);
	}

	// ---- screen and history ---------------------------------------------------

	void historyIsCappedByScrollbackLines() {
		auto item = std::make_unique<TestItem>();
		item->setFontFamily("monospace");
		item->setPaddingX(0);
		item->setPaddingY(0);
		item->setScrollbackLines(50);
		item->setCommand("/bin/sh -c \"seq 1 300; sleep 3\"");
		item->setSize({640, 100});
		item->complete();
		item->start();
		QTRY_VERIFY_WITH_TIMEOUT(item->screenText().contains("300"), 3000);
		QCOMPARE(item->scrollbackCount(), 50);
	}

	// ---- the clipboard for programs (OSC 52) ----

	void programsCopyToTheClipboard() {
		QGuiApplication::clipboard()->setText("before");
		auto t = make("printf '\\033]52;c;%s\\a' \"$(printf 'gr\\303\\274\\303\\237e\\nline 2' | base64)\"; sleep 5");
		QTRY_COMPARE_WITH_TIMEOUT(QGuiApplication::clipboard()->text(), QString::fromUtf8("grüße\nline 2"), 3000);
	}

	void ringsTheBellAtMostTenTimesASecond() {
		auto t = make("read x; printf '\\a\\a\\a\\a'; sleep 0.3; printf '\\a'; printf '\\033]0;x\\a'; echo done; sleep 5");
		QSignalSpy bell(t.get(), &TerminalItem::bell);
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(bell.count(), 2, 1000); // the one that ends a title does not count
	}

	// ---- progress reports (OSC 9;4) ----

	void programsReportProgress_data() {
		QTest::addColumn<QString>("report");
		QTest::addColumn<QString>("state");
		QTest::addColumn<int>("progress");
		QTest::newRow("normal") << "1;40" << "normal" << 40;
		QTest::newRow("start") << "1;0" << "normal" << 0;
		QTest::newRow("no percentage") << "1" << "normal" << 0; // as the library reads it
		QTest::newRow("error") << "2;60" << "error" << 60;
		QTest::newRow("error, no percentage") << "2" << "error" << -1;
		QTest::newRow("busy") << "3" << "busy" << -1;
		QTest::newRow("paused") << "4;100" << "paused" << 100;
	}

	void programsReportProgress() {
		QFETCH(QString, report);
		QFETCH(QString, state);
		QFETCH(int, progress);
		auto t = make("printf '\\033]9;4;" + report + "\\a'; read x; printf '\\033]9;4;0\\a'; sleep 5");
		QTRY_COMPARE_WITH_TIMEOUT(t->progressState(), state, 3000);
		QCOMPARE(t->progress(), progress);
		t->sendText("\n");
		QTRY_COMPARE_WITH_TIMEOUT(t->progressState(), QString(), 3000);
		QCOMPARE(t->progress(), -1);
	}

	void progressEndsWithTheProgram() {
		auto t = make("printf '\\033]9;4;1;40\\a'; read x; printf '\\033]9;4;1;41\\a'");
		QTRY_COMPARE_WITH_TIMEOUT(t->progress(), 40, 3000);
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(!t->running(), 3000);
		QTest::qWait(50);
		QCOMPARE(t->progressState(), QString());
	}

	void aFloodOfProgressEndsAtTheNewest() {
		auto t = make("read x; for i in $(seq 1 3000); do printf '\\033]9;4;1;%d\\a' $((i % 100)); done; printf '\\033]9;4;1;77\\adone'; sleep 5");
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 5000);
		QTRY_COMPARE_WITH_TIMEOUT(t->progress(), 77, 1000);
	}

	// ---- program status (OSC 7501) ----

	void programsReportTheirStatus() {
		// "QXBwbHk/" is "Apply?"
		auto t = make("s() { printf '\\033]7501;%s\\033\\\\' \"$1\"; }; s state=working:progress=40; read x; s state=blocked:kind=permission:msg=QXBwbHk/; "
		              "s state=blocked:kind=permission:msg=QXBwbHk/; read x; s state=working; read x; s state=done; sleep 5");
		QSignalSpy attention(t.get(), &TerminalItem::attentionRequested);
		QTRY_VERIFY_WITH_TIMEOUT(t->statusWorking(), 3000);
		QCOMPARE(t->statusProgress(), 40);
		t->sendText("\n");
		QTRY_COMPARE_WITH_TIMEOUT(attention.count(), 1, 3000);
		QCOMPARE(attention[0], (QVariantList {"blocked", "permission", "Apply?"}));
		QVERIFY(t->statusFresh());
		QVERIFY(!t->statusWorking());
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->statusWorking(), 3000);
		QCOMPARE(t->statusAttention(), QString());
		QCOMPARE(t->statusProgress(), -1);
		t->sendText("\n");
		QTRY_COMPARE_WITH_TIMEOUT(attention.count(), 2, 3000);
		QCOMPARE(attention[1][0].toString(), QString("done"));
	}

	void programsThatGoOnBySoonAreNotTold() {
		auto t = make("printf '\\033]7501;state=blocked\\a'; sleep 0.1; printf '\\033]7501;state=working\\a'; sleep 5");
		QSignalSpy attention(t.get(), &TerminalItem::attentionRequested);
		QTRY_VERIFY_WITH_TIMEOUT(t->statusWorking(), 3000);
		QTest::qWait(700);
		QCOMPARE(attention.count(), 0);
	}

	void aShellPromptEndsTheWork() {
		auto t = make("printf '\\033]7501;state=working\\a\\033]7501;state=error:id=a\\a'; read x; printf '\\033]133;A\\a$ '; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->statusWorking(), 3000);
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(!t->statusWorking(), 3000);
		QCOMPARE(t->statusAttention(), QString("error"));
	}

	void answersWhetherItKnowsProgramStatus() {
		auto t = make("stty raw -echo; printf '\\033]7501;?\\033\\\\'; head -c 20 | tr -d '\\033'; sleep 5", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("]7501;?:states="), 3000);
	}

	// ---- password prompts ----

	void passwordPromptsAreNoticed() {
		auto t = make("read a; stty -echo; read b; stty echo; read c; stty raw -echo; echo raw; sleep 5");
		QSignalSpy changed(t.get(), &TerminalItem::passwordInputChanged);
		QTest::qWait(500);
		QVERIFY(!t->passwordInput());
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->passwordInput(), 3000);
		t->sendText("secret\n");
		QTRY_VERIFY_WITH_TIMEOUT(!t->passwordInput(), 3000);
		t->sendText("\n"); // no line editing either: a shell or an editor
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("raw"), 3000);
		QTest::qWait(500);
		QCOMPARE(changed.count(), 2);
	}

	void passwordPromptsEndWithTheProgram() {
		auto t = make("stty -echo; read a; exit 3");
		QSignalSpy exited(t.get(), &TerminalItem::exited);
		QTRY_VERIFY_WITH_TIMEOUT(t->passwordInput(), 3000);
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(!t->passwordInput(), 3000);
	}

	void aLockTakesTheCursorsPlace() {
		auto t = make("stty -echo; printf '\\033[?25l'; read a; sleep 5"); // also with a hidden cursor
		t->setCursorColor(QColor(255, 0, 0));
		const auto painted = [&](int column) {
			QImage image(QSize(640, 320), QImage::Format_RGB32);
			QPainter p(&image);
			t->paint(&p);
			p.end();
			int count = 0;
			for (int y = 0; y < static_cast<int>(t->cellHeight()); y++) {
				for (int x = static_cast<int>(column * t->cellWidth()); x < 640; x++) {
					const auto c = image.pixelColor(x, y);
					if (c.red() > 150 && c.green() < 80) count++;
				}
			}
			return count;
		};
		QTRY_VERIFY_WITH_TIMEOUT(t->passwordInput(), 3000);
		QTRY_VERIFY_WITH_TIMEOUT(painted(0) > 10, 1000);
		QCOMPARE(painted(2), 0); // two cells at most
		t->setPasswordLock(false);
		QCOMPARE(painted(0), 0);
		t->setPasswordLock(true);
		t->sendText("\n");
		t->sendText("\n");
		QVERIFY(painted(0) > 10);
	}

	void tellsWhenSomethingWasCopied() {
		auto t = make("read x; printf '\\033]52;p;aGk=\\a\\033]52;c;aGk=\\adone'; sleep 5");
		QSignalSpy copied(t.get(), &TerminalItem::copied);
		t->copySelection(); // nothing selected
		QCOMPARE(copied.count(), 0);
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(copied.count(), 1, 1000); // not for the middle-click selection
		t->selectAll();
		QCOMPARE(copied.count(), 1);
		t->copySelection();
		QCOMPARE(copied.count(), 2);
		t->copyAll();
		QCOMPARE(copied.count(), 3);
	}

	void programsCopyALot() {
		QGuiApplication::clipboard()->setText("before");
		auto t = make("printf '\\033]52;c;'; seq 1 60000 | base64 -w0; printf '\\033\\\\'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::clipboard()->text().endsWith("59999\n60000\n"), 5000);
		QVERIFY(QGuiApplication::clipboard()->text().startsWith("1\n2\n"));
	}

	void programsCannotEmptyTheClipboard() {
		QGuiApplication::clipboard()->setText("before");
		auto t = make("printf '\\033]52;c;\\a\\033]52;c;!\\adone'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 3000);
		QTest::qWait(50);
		QCOMPARE(QGuiApplication::clipboard()->text(), QString("before"));
	}

	void programsCannotCopyWhenOff() {
		QGuiApplication::clipboard()->setText("before");
		auto t = make("read x; printf '\\033]52;c;aGk=\\adone'; sleep 5");
		t->setProgramClipboard("off");
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 3000);
		QTest::qWait(50);
		QCOMPARE(QGuiApplication::clipboard()->text(), QString("before"));
	}

	void programsReadTheClipboardOnlyWhenAllowed() {
		// The answer is OSC 52 ; c ; base64 ST; "secret" is c2VjcmV0.
		QGuiApplication::clipboard()->setText("secret");
		const QString ask = "stty raw -echo; read x </dev/null; head -c 1 >/dev/null; printf '\\033]52;c;?\\a'; sleep 1; "
		                    "dd bs=200 count=1 iflag=nonblock 2>/dev/null | tr -d '\\033\\007'; printf '|end'; sleep 5";
		auto t = make(ask);
		QTest::qWait(100);
		t->sendText("x");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("|end"), 4000);
		QVERIFY(!t->screenText().contains("c2VjcmV0"));

		auto reader = make(ask);
		reader->setProgramClipboard("readWrite");
		QTest::qWait(100);
		reader->sendText("x");
		QTRY_VERIFY_WITH_TIMEOUT(reader->screenText().contains("|end"), 4000);
		QVERIFY2(reader->screenText().contains("52;c;c2VjcmV0"), qPrintable(reader->screenText().simplified()));
	}

	void saysThatItHasAClipboard() {
		const QString ask = "stty raw -echo; head -c 1 >/dev/null; printf '\\033[c'; head -c %1 | tr -d '\\033'; printf '|end'; sleep 5";
		auto t = make(ask.arg(12));
		QTest::qWait(100);
		t->sendText("x");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("[?62;22;52c|end"), 3000);
		auto off = make(ask.arg(9));
		off->setProgramClipboard("off");
		QTest::qWait(100);
		off->sendText("x");
		QTRY_VERIFY_WITH_TIMEOUT(off->screenText().contains("[?62;22c|end"), 3000);
	}

	void historyIsCappedByMemory() {
		auto t = std::make_unique<TestItem>();
		t->setScrollbackLines(1000000);
		t->setScrollbackMemory(2);
		t->setArguments({"/bin/sh", "-c", "seq 1 30000; echo done; sleep 5"});
		t->setSize({640, 320});
		t->complete();
		t->start();
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 5000);
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollbackCount() > 100, 1000);
		QVERIFY(t->scrollbackCount() < 20000);
		QVERIFY(t->memoryUsage() < 4000000);
	}

	void historyWithoutAMemoryLimit() {
		auto t = std::make_unique<TestItem>();
		t->setScrollbackLines(1000000);
		t->setScrollbackMemory(0);
		t->setArguments({"/bin/sh", "-c", "seq 1 30000; echo done; sleep 5"});
		t->setSize({640, 320});
		t->complete();
		t->start();
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 5000);
		QVERIFY(t->scrollbackCount() > 29000);
	}

	void idleHistoryIsCompressedAndStaysReadable() {
		auto t = make("seq 1 9000; echo done; read x; seq 1 10; echo more; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 3000);
		const auto full = t->memoryUsage();
		QVERIFY(full > 3000000);
		QTRY_VERIFY_WITH_TIMEOUT(t->memoryUsage() < full / 3, 3000);

		// Searching reads all of it, and unpacks it for that; then it is packed again.
		t->search("4321", false, true, false);
		QCOMPARE(t->searchMatchCount(), 1);
		QVERIFY(t->memoryUsage() > full / 2);
		QTRY_VERIFY_WITH_TIMEOUT(t->memoryUsage() < full / 3, 3000);
		t->endSearch();

		// Copying everything: nothing is missing.
		t->copyAll();
		const auto lines = QGuiApplication::clipboard()->text().split('\n');
		QCOMPARE(lines.at(0), QString("1"));
		QCOMPARE(lines.at(8999), QString("9000"));
		QTRY_VERIFY_WITH_TIMEOUT(t->memoryUsage() < full / 3, 3000);

		// Scrolled up to the oldest line, and new output after that.
		t->setScrollOffset(t->scrollbackCount());
		const auto top = paintedAt(t.get(), 0, 0);
		QVERIFY(top.isValid());
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("more"), 3000);
		QTRY_VERIFY_WITH_TIMEOUT(t->memoryUsage() < full / 3, 3000);
	}

	void leavingFullScreenRestoresTheMainScreen() {
		auto t = make("printf 'main text'; printf '\\033[?1049h\\033[2Jfull screen'; sleep 1; printf '\\033[?1049l'; sleep 3");
		QTRY_VERIFY_WITH_TIMEOUT(t->altScreen() && t->screenText().contains("full screen"), 3000);
		QTRY_VERIFY_WITH_TIMEOUT(!t->altScreen(), 3000);
		QVERIFY(t->screenText().contains("main text"));
		QVERIFY(!t->screenText().contains("full screen"));
	}

	void appSeesTheNewSizeAfterResize() {
		auto t = make("sleep 1; stty size; sleep 3", 800, 320);
		t->setSize({400, 200});
		const QString expected = QStringLiteral("%1 %2").arg(t->rows()).arg(t->columns());
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains(expected), 4000);
	}

	void paintsPaletteAndTrueColors() {
		auto t = make("printf '\\033[41m  \\033[0m\\033[48;2;10;20;30m  \\033[0m'; sleep 3");
		QVariantList palette;
		for (int i = 0; i < 16; i++) palette << QColor::fromRgb(i * 10, 100, 200 - i * 10);
		t->setPalette(palette);
		t->setBackground(QColor(0, 0, 0));
		QTRY_VERIFY_WITH_TIMEOUT(t->running(), 1000);
		QTest::qWait(300);

		QImage img(t->size().toSize(), QImage::Format_ARGB32);
		img.fill(Qt::transparent);
		QPainter painter(&img);
		t->paint(&painter);
		painter.end();

		const auto red = cellCenter(t.get(), 0, 0).toPoint();
		const auto rgb = cellCenter(t.get(), 2, 0).toPoint();
		QCOMPARE(img.pixelColor(red).name(), QColor::fromRgb(10, 100, 190).name()); // palette entry 1
		QCOMPARE(img.pixelColor(rgb).name(), QColor::fromRgb(10, 20, 30).name());
	}

	void keepsTextReadable() {
		// White on almost white: an underlined letter, a block, faint and hidden text.
		auto t = make("printf '\\033[38;2;255;255;255m\\033[4mM\\033[24m\\342\\226\\210\\033[4;2mM\\033[22;8mM\\033[0m'; sleep 3");
		t->setBackground(QColor("#f5f7f0"));
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("M"), 3000);
		// The darkest pixel of a cell.
		const auto darkest = [&t](int column) {
			QImage img(t->size().toSize(), QImage::Format_ARGB32_Premultiplied);
			img.fill(Qt::transparent);
			QPainter painter(&img);
			t->paint(&painter);
			painter.end();
			const auto center = cellCenter(t.get(), column, 0);
			int least = 255;
			for (int x = int(center.x() - t->cellWidth() / 2) + 1; x < int(center.x() + t->cellWidth() / 2) - 1; x++) {
				for (int y = int(center.y() - t->cellHeight() / 2); y < int(center.y() + t->cellHeight() / 2); y++) least = std::min(least, img.pixelColor(x, y).lightness());
			}
			return least;
		};
		QVERIFY(darkest(0) > 235); // off by default
		t->setMinimumContrast(3);
		const int text = darkest(0);
		QVERIFY(text < 160);
		QVERIFY(darkest(1) > 235); // a part of a picture
		const int faint = darkest(2);
		QVERIFY(faint > text + 20 && faint < 220);
	}

	void leavesTheBackgroundOut() {
		auto t = make("printf 'a \\033[41m  \\033[0m'; sleep 3");
		t->setBackground(QColor(1, 2, 3));
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("a"), 3000);
		const auto paint = [&t] {
			QImage img(t->size().toSize(), QImage::Format_ARGB32_Premultiplied);
			img.fill(Qt::transparent);
			QPainter painter(&img);
			t->paint(&painter);
			return img;
		};
		const auto empty = cellCenter(t.get(), 5, 2).toPoint();
		const auto red = cellCenter(t.get(), 2, 0).toPoint();
		QCOMPARE(paint().pixelColor(empty), QColor(1, 2, 3));
		QVERIFY(t->setProperty("paintsBackground", false));
		const auto img = paint();
		QCOMPARE(img.pixelColor(empty).alpha(), 0);
		QCOMPARE(img.pixelColor(red).alpha(), 255); // a color the program has set
	}

	// ---- synchronized output ----

private:
	// ---- fast drawing of text, lines and blocks ----

	static QImage paintedAtScale(TestItem* t, qreal scale) {
		QImage img((t->size() * scale).toSize(), QImage::Format_ARGB32_Premultiplied);
		img.fill(Qt::black);
		QPainter painter(&img);
		painter.scale(scale, scale);
		t->paint(&painter);
		return img;
	}

	// A terminal that shows exactly this, without a cursor.
	static std::unique_ptr<TestItem> showing(const QString& text) {
		auto t = make("sleep 30");
		t->writeToTerminal("\x1b[?25l\x1b[H" + text.toUtf8());
		return t;
	}

	// The pixels of a cell, as in paint().
	static QRect cellPixels(TerminalItem* t, int col, int row, qreal scale) {
		const QPoint from(qRound(col * t->cellWidth() * scale), qRound(row * t->cellHeight() * scale));
		const QPoint to(qRound((col + 1) * t->cellWidth() * scale), qRound((row + 1) * t->cellHeight() * scale));
		return {from, to - QPoint(1, 1)};
	}

private slots:
	void textLooksAsDrawnOneByOne_data() {
		QTest::addColumn<qreal>("scale");
		for (const qreal scale: {1.0, 1.25, 1.5, 1.75, 2.0}) QTest::newRow(qPrintable(QString::number(scale))) << scale;
	}

	void textLooksAsDrawnOneByOne() {
		QFETCH(qreal, scale);
		// Characters of the font, of other fonts, wide, joined and colored ones.
		const QStringList lines {
		    QStringLiteral("The quick brown fox -> != fi ffl 0123 {}[]()"), QStringLiteral("ÄÖÜß éèñ Ωλμ Жщя €£ “x” … ↑→ ∑≠ ●■▲"),
		    QStringLiteral("x漢字y 한글 é ⚡ ❤ ❯ 😀 ✓ \ue0b0"), QStringLiteral("AVAVA WAWA iiii MMMM ____ |||| ////")};
		struct Look {
			QByteArray codes;
			bool bold;
			bool italic;
			QColor color;
		};
		const std::vector<Look> looks {{"", false, false, {200, 210, 220}}, {"1;", true, false, {250, 120, 90}}, {"3;", false, true, {90, 220, 90}}, {"1;3;", true, true, {90, 120, 250}}};
		const auto t = make("sleep 30", 640, 600);
		t->setLigatures(false); // the font may have some
		t->writeToTerminal("\x1b[?25l\x1b[H");
		for (const auto& look: looks) {
			const auto color = QByteArray::number(look.color.red()) + ";" + QByteArray::number(look.color.green()) + ";" + QByteArray::number(look.color.blue());
			for (const auto& line: lines) t->writeToTerminal("\x1b[" + look.codes + "38;2;" + color + "m" + line.toUtf8() + "\x1b[0m\r\n");
		}
		const auto actual = paintedAtScale(t.get(), scale);

		QImage expected(actual.size(), actual.format());
		expected.fill(actual.pixelColor(actual.width() - 1, actual.height() - 1));
		QPainter p(&expected);
		p.scale(scale, scale);
		p.setRenderHint(QPainter::TextAntialiasing, true);
		QFont font(QStringLiteral("monospace"));
		font.setStyleHint(QFont::Monospace);
		font.setFixedPitch(true);
		font.setKerning(false);
		font.setPointSizeF(t->fontSize());
		const qreal ascent = QFontMetricsF(font).ascent();
		int row = 0;
		for (const auto& look: looks) {
			font.setBold(look.bold);
			font.setItalic(look.italic);
			p.setFont(font);
			p.setPen(look.color);
			for (const auto& line: lines) {
				int col = 0;
				for (const auto c: line.toUcs4()) {
					const char32_t character = c;
					if (c != U' ') p.drawText(QPointF(col * t->cellWidth(), row * t->cellHeight() + ascent), QString::fromUcs4(&character, 1));
					col += (c >= 0x3000 && c < 0xe000) || c == 0x26a1 || c > 0x10000 ? 2 : 1;
				}
				row++;
			}
		}
		p.end();
		for (int y = 0; y < actual.height(); y++) {
			for (int x = 0; x < actual.width(); x++) {
				if (actual.pixel(x, y) == expected.pixel(x, y)) continue;
				QFAIL(qPrintable(QStringLiteral("differs in column %1, row %2").arg(x / scale / t->cellWidth()).arg(y / scale / t->cellHeight())));
			}
		}
	}

	void ligaturesOfTheFont_data() {
		QTest::addColumn<QString>("family");
		QTest::addColumn<qreal>("scale");
		for (const auto* family: {"Fira Code", "JetBrainsMono Nerd Font"}) {
			for (const qreal scale: {1.0, 1.75}) QTest::addRow("%s %g", family, scale) << QString(family) << scale;
		}
	}

	void ligaturesOfTheFont() {
		QFETCH(QString, family);
		QFETCH(qreal, scale);
		if (!QFontDatabase::hasFamily(family)) QSKIP("This font is not installed");

		// The characters are exactly as wide as the cells then.
		const qreal size = family == "Fira Code" ? 10 : 11;
		const auto shown = [&](const QByteArray& text, bool ligatures) {
			const auto t = make("sleep 30");
			t->setFontFamily(family);
			t->setFontSize(size);
			t->setLigatures(ligatures);
			t->writeToTerminal("\x1b[?25l\x1b[H" + text);
			return paintedAtScale(t.get(), scale);
		};
		// Looks like the whole text drawn by Qt at once, in every style.
		for (const auto& [codes, bold, italic]: std::vector<std::tuple<QByteArray, bool, bool>> {{"0", false, false}, {"1", true, false}, {"3", false, true}, {"1;3", true, true}}) {
			const auto text = QStringLiteral("a->b != === <=> |> www x::y");
			const auto t = make("sleep 30");
			t->setFontFamily(family);
			t->setFontSize(size);
			QVERIFY(t->ligatures());
			t->writeToTerminal("\x1b[?25l\x1b[H\x1b[" + codes + ";38;2;200;210;220m" + text.toUtf8());
			const auto actual = paintedAtScale(t.get(), scale);
			QImage expected(actual.size(), actual.format());
			expected.fill(actual.pixelColor(actual.width() - 1, actual.height() - 1));
			QPainter p(&expected);
			p.scale(scale, scale);
			QFont font(family);
			font.setStyleHint(QFont::Monospace);
			font.setFixedPitch(true);
			font.setKerning(false);
			font.setPointSizeF(t->fontSize());
			const qreal ascent = QFontMetricsF(font).ascent();
			QCOMPARE(QFontMetricsF(font).horizontalAdvance(QLatin1Char('M')), t->cellWidth());
			font.setBold(bold);
			font.setItalic(italic);
			p.setFont(font);
			p.setPen(QColor(200, 210, 220));
			int col = 0;
			for (const auto& word: text.split(' ')) {
				p.drawText(QPointF(col * t->cellWidth(), ascent), word);
				col += static_cast<int>(word.size()) + 1;
			}
			p.end();
			QCOMPARE(actual, expected);
			QVERIFY(actual != shown("\x1b[" + codes + ";38;2;200;210;220m" + text.toUtf8(), false));
		}

		// Not across colors, styles, spaces and wide characters.
		const auto same = [&](const QByteArray& text) { return shown(text, true) == shown(text, false); };
		QVERIFY(!same("!="));
		QVERIFY(same("\x1b[31m!\x1b[32m="));
		QVERIFY(same("!\x1b[1m="));
		QVERIFY(same("! ="));
		QVERIFY(same("!\xe6\xbc\xa2="));
		QVERIFY(same("!\r\n="));
		QVERIFY(!same("!\x1b[41m=")); // another background is fine

		// Taken apart at the cursor, whatever it stands on, and only there.
		const auto t = make("sleep 30");
		t->setFontFamily(family);
		t->writeToTerminal("\x1b[H!=  !=\x1b[6 q");
		const auto at = [&](int col, bool ligatures) {
			t->setLigatures(ligatures);
			t->writeToTerminal("\x1b[1;" + QByteArray::number(col + 1) + "H");
			return paintedAtScale(t.get(), scale);
		};
		const auto cells = [&](const QImage& img, int from) {
			return img.copy(cellPixels(t.get(), from, 0, scale).united(cellPixels(t.get(), from + 1, 0, scale)));
		};
		for (const int col: {0, 1}) {
			QCOMPARE(cells(at(col, true), 0), cells(at(col, false), 0));
			QVERIFY(cells(at(col, true), 4) != cells(at(col, false), 4));
		}
		QVERIFY(cells(at(3, true), 0) != cells(at(3, false), 0));
		t->writeToTerminal("\x1b[?25l"); // a hidden cursor leaves them alone
		QVERIFY(cells(at(0, true), 0) != cells(at(0, false), 0));
	}

	void linesJoinWithoutGaps_data() { textLooksAsDrawnOneByOne_data(); }

	void linesJoinWithoutGaps() {
		QFETCH(qreal, scale);
		const auto edge = [&](TestItem* t, const QImage& img, int col, int row, Qt::Edge side) {
			const auto r = cellPixels(t, col, row, scale);
			QList<QRgb> out;
			if (side == Qt::LeftEdge || side == Qt::RightEdge) for (int y = r.top(); y <= r.bottom(); y++) out << img.pixel(side == Qt::LeftEdge ? r.left() : r.right(), y);
			else for (int x = r.left(); x <= r.right(); x++) out << img.pixel(x, side == Qt::TopEdge ? r.top() : r.bottom());
			return out;
		};
		// Each group ends at this edge just like the straight line in front of it.
		const std::vector<std::pair<Qt::Edge, QStringList>> groups {
		    {Qt::RightEdge, {"─┌└├┬┴┼╭╰╶╾┎┖┞┟┠┭┰┱┸┹╀╁╂╃╅╉╓╙╟╥╨╫", "━┍┏┕┗┝┡┢┣┮┯┲┳┶┷┺┻┾┿╄╆╇╈╊╋╺╼", "═╒╔╘╚╞╠╤╦╧╩╪╬"}},
		    {Qt::LeftEdge, {"─┐┘┤┬┴┼╮╯╴╼┒┚┦┧┨┮┰┲┶┸┺┾╀╁╂╄╆╊╖╜╢╥╨╫", "━┑┓┙┛┥┩┪┫┭┯┱┳┵┷┹┻┽┿╃╅╇╈╉╋╸╾", "═╕╗╛╝╡╣╤╦╧╩╪╬"}},
		    {Qt::BottomEdge, {"│┌┐├┤┬┼╭╮╷╿┍┑┝┞┡┥┦┩┭┮┯┽┾┿╀╃╄╇╒╕╞╡╤╪", "┃┎┏┒┓┟┠┢┣┧┨┪┫┰┱┲┳╁╂╅╆╈╉╊╋╻╽", "║╓╔╖╗╟╠╢╣╥╦╫╬"}},
		    {Qt::TopEdge, {"│└┘├┤┴┼╯╰╵╽┕┙┝┟┢┥┧┪┵┶┷┽┾┿╁╅╆╈╘╛╞╡╧╪", "┃┖┗┚┛┞┠┡┣┦┨┩┫┸┹┺┻╀╂╃╄╇╉╊╋╹╿", "║╙╚╜╝╟╠╢╣╨╩╫╬"}}};
		for (const auto& [side, lines]: groups) {
			for (const auto& line: lines) {
				const auto t = showing(line);
				const auto img = paintedAtScale(t.get(), scale);
				auto expected = edge(t.get(), img, 0, 0, side);
				QVERIFY(QSet<QRgb>(expected.begin(), expected.end()).size() == 2); // some of the line, some without
				// Cells are not all equally large on a scaled screen: compare how much is drawn.
				const auto amount = [](const QList<QRgb>& pixels) {
					return std::ranges::count_if(pixels, [&](QRgb c) { return qGray(c) > 100; });
				};
				for (int i = 1; i < line.size(); i++) QVERIFY2(amount(edge(t.get(), img, i, 0, side)) == amount(expected), qPrintable(line[i]));
			}
		}

		// Straight lines and blocks over several cells are one solid rectangle.
		const auto solidArea = [&](const QString& text, const QRect& cells) {
			const auto t = showing(text);
			const auto img = paintedAtScale(t.get(), scale);
			const auto first = cellPixels(t.get(), cells.left(), cells.top(), scale);
			const auto last = cellPixels(t.get(), cells.right(), cells.bottom(), scale);
			const auto color = img.pixel(first.center());
			for (int y = first.top(); y <= last.bottom(); y++) {
				for (int x = first.left(); x <= last.right(); x++) if (img.pixel(x, y) != color) return false;
			}
			return color != img.pixel(img.width() - 1, img.height() - 1);
		};
		QVERIFY(solidArea("███\r\n███\r\n███", {0, 0, 3, 3}));
		QVERIFY(solidArea("▌\x1b[7m▌\x1b[0m", {0, 0, 1, 1}) == false); // the check itself works
		QVERIFY(solidArea("\x1b[7m   \x1b[0m█\r\n█\x1b[7m   \x1b[0m", {0, 0, 4, 2}));
		for (const auto& line: {QStringLiteral("───"), QStringLiteral("│\r\n│\r\n│")}) {
			const auto t = showing(line);
			const auto img = paintedAtScale(t.get(), scale);
			const bool across = line[0] == QChar(0x2500);
			const auto cell = cellPixels(t.get(), 0, 0, scale);
			const auto end = cellPixels(t.get(), across ? 2 : 0, across ? 0 : 2, scale);
			for (int i = 0; i <= (across ? end.right() : end.bottom()); i++) {
				const auto at = across ? QPoint(i, cell.center().y()) : QPoint(cell.center().x(), i);
				bool drawn = false;
				for (const int off: {-1, 0, 1}) drawn |= qGray(img.pixel(across ? at + QPoint(0, off) : at + QPoint(off, 0))) > 100;
				QVERIFY2(drawn, qPrintable(QString::number(i)));
			}
		}
	}

	void boxCharactersStayInTheirCell() {
		for (const qreal scale: {1.0, 1.75}) {
			for (char32_t c = 0x2500; c <= 0x28ff; c = c == 0x259f ? 0x2801 : c + 1) {
				const auto text = QString::fromUcs4(&c, 1);
				static const auto t = make("sleep 30");
				t->writeToTerminal("\x1b[?25l\x1b[2J\x1b[2;3H" + text.toUtf8());
				const auto img = paintedAtScale(t.get(), scale);
				const auto cell = cellPixels(t.get(), 2, 1, scale);
				const auto background = img.pixel(img.width() - 1, img.height() - 1);
				bool inside = false;
				for (int y = 0; y < cell.bottom() + 20; y++) {
					for (int x = 0; x < cell.right() + 20; x++) {
						if (img.pixel(x, y) == background) continue;
						QVERIFY2(cell.contains(x, y), qPrintable(text));
						inside = true;
					}
				}
				QVERIFY2(inside, qPrintable(QStringLiteral("nothing drawn for U+%1").arg(static_cast<uint>(c), 0, 16)));
			}
		}
	}

	void blocksAndBraille() {
		const auto t = showing(QStringLiteral("▀▄▌▐▖▗▘▝▙▚▛▜▞▟ ⠁⠈⡀⢀⣿"));
		const auto img = paintedAtScale(t.get(), 1);
		const auto at = [&](int col, qreal x, qreal y) {
			const auto r = cellPixels(t.get(), col, 0, 1);
			return qGray(img.pixel(r.left() + static_cast<int>(r.width() * x), r.top() + static_cast<int>(r.height() * y))) > 100;
		};
		// upper left, upper right, lower left, lower right
		const QStringList quarters {"1100", "0011", "1010", "0101", "0010", "0001", "1000", "0100", "1011", "1001", "1110", "1101", "0110", "0111"};
		for (int i = 0; i < quarters.size(); i++) {
			QString found;
			for (const qreal y: {0.25, 0.75}) for (const qreal x: {0.25, 0.75}) found += at(i, x, y) ? '1' : '0';
			QCOMPARE(found, quarters[i]);
		}
		const auto dots = [&](int col) {
			const auto r = cellPixels(t.get(), col, 0, 1);
			QStringList found;
			for (int row = 0; row < 4; row++) {
				for (int column = 0; column < 2; column++) {
					const QRect part(r.left() + r.width() * column / 2, r.top() + r.height() * row / 4, r.width() / 2, r.height() / 4);
					bool any = false;
					for (int y = part.top(); y <= part.bottom(); y++) for (int x = part.left(); x <= part.right(); x++) any |= qGray(img.pixel(x, y)) > 100;
					if (any) found << QStringLiteral("%1%2").arg(column).arg(row);
				}
			}
			return found.join(' ');
		};
		QCOMPARE(dots(15), "00");
		QCOMPARE(dots(16), "10");
		QCOMPARE(dots(17), "03");
		QCOMPARE(dots(18), "13");
		QCOMPARE(dots(19), "00 10 01 11 02 12 03 13");
	}

	void boxCharactersOfTheFont() {
		const auto t = showing(QStringLiteral("│\r\n│"));
		QVERIFY(t->drawBoxCharacters());
		const auto ours = paintedAtScale(t.get(), 1);
		t->setDrawBoxCharacters(false);
		const auto fonts = paintedAtScale(t.get(), 1);
		QVERIFY(fonts != ours);
		QImage expected(ours.size(), ours.format());
		expected.fill(ours.pixel(ours.width() - 1, ours.height() - 1));
		QPainter p(&expected);
		p.setRenderHint(QPainter::TextAntialiasing, true);
		QFont font(QStringLiteral("monospace"));
		font.setStyleHint(QFont::Monospace);
		font.setFixedPitch(true);
		font.setKerning(false);
		font.setPointSizeF(t->fontSize());
		p.setFont(font);
		const auto cell = cellPixels(t.get(), 0, 0, 1);
		QColor text;
		for (int x = cell.left(); x <= cell.right(); x++) if (const auto c = ours.pixelColor(x, cell.center().y()); c != expected.pixelColor(0, 0)) text = c;
		p.setPen(text);
		for (int row = 0; row < 2; row++) p.drawText(QPointF(0, row * t->cellHeight() + QFontMetricsF(font).ascent()), QStringLiteral("│"));
		p.end();
		QCOMPARE(fonts, expected);
		t->setDrawBoxCharacters(true);
		QCOMPARE(paintedAtScale(t.get(), 1), ours);
	}

private:
	// ---- images (Kitty graphics) ----

	static QImage painted(TestItem* t) {
		QImage img(t->size().toSize(), QImage::Format_ARGB32);
		QPainter painter(&img);
		t->paint(&painter);
		painter.end();
		return img;
	}

	static QByteArray image(const QByteArray& control, const QByteArray& data) {
		return "\x1b_G" + control + ";" + data.toBase64() + "\x1b\\";
	}

	// An RGB image in one color.
	static QByteArray solid(int w, int h, const QColor& color) {
		QByteArray out;
		for (int i = 0; i < w * h; i++) {
			out += static_cast<char>(color.red());
			out += static_cast<char>(color.green());
			out += static_cast<char>(color.blue());
		}
		return out;
	}

private slots:
	void paintsImagesWhereTheyAre() {
		const auto t = make("sleep 30");
		// 4 by 2 cells from the third column of the second row on, scaled up from 2x2 pixels
		t->writeToTerminal("\x1b[2;3H" + image("a=T,f=24,s=2,v=2,c=4,r=2,q=2", solid(2, 2, {200, 0, 0})));
		const auto red = QColor(200, 0, 0);
		QCOMPARE(paintedAt(t.get(), 2, 1), red);
		QCOMPARE(paintedAt(t.get(), 5, 2), red);
		QVERIFY(paintedAt(t.get(), 1, 1) != red);
		QVERIFY(paintedAt(t.get(), 6, 1) != red);
		QVERIFY(paintedAt(t.get(), 2, 0) != red);
		QVERIFY(paintedAt(t.get(), 2, 3) != red);

		// It moves with the text, also partly out of the view.
		t->writeToTerminal("\x1b[" + QByteArray::number(t->screenText().count('\n') + 1) + ";1H\n\n");
		QCOMPARE(paintedAt(t.get(), 2, 0), red);
		QVERIFY(paintedAt(t.get(), 2, 1) != red);
	}

	void imageLayers() {
		const auto t = make("sleep 30");
		const auto img = solid(1, 1, {0, 200, 0});
		const auto place = [&](const QByteArray& z) {
			t->writeToTerminal("\x1b_Ga=d,d=A,q=2\x1b\\\x1b[H\x1b[48;2;0;0;200m \x1b[38;2;250;0;0m\u2588\x1b[0m \x1b[H"
			                   + image("a=T,C=1,f=24,s=1,v=1,c=3,r=1,q=2,z=" + z, img));
		};
		const QColor green(0, 200, 0), blue(0, 0, 200);
		const auto isText = [&] { return paintedAt(t.get(), 1, 0).red() > 200; };
		place("1"); // above the text
		QCOMPARE(paintedAt(t.get(), 0, 0), green);
		QVERIFY(!isText());
		place("-1"); // below the text
		QCOMPARE(paintedAt(t.get(), 0, 0), green);
		QVERIFY(isText());
		place("-1073741825"); // below cell backgrounds
		QCOMPARE(paintedAt(t.get(), 0, 0), blue);
		QCOMPARE(paintedAt(t.get(), 2, 0), green);
		QVERIFY(isText());
	}

	void textGoesBelowTallImages() {
		// As `kitten icat` does it; the output can arrive in pieces of any size.
		for (const int piece : {0, 1, 7}) {
			for (const int startRow : {1, 5, 1000}) {
				const auto t = make("sleep 30");
				const int rows = static_cast<int>(t->screenText().count('\n')) + 1;
				const auto write = [&](const QByteArray& bytes) {
					if (piece == 0) t->writeToTerminal(bytes);
					else for (qsizetype i = 0; i < bytes.size(); i += piece) t->writeToTerminal(bytes.mid(i, piece));
				};
				const auto red = QColor(200, 0, 0);
				for (const int height : {rows - 1, rows, 2 * rows, 2 * rows + 1, 4 * rows}) {
					const auto size = QByteArray::number(height);
					write("\x1b[" + QByteArray::number(startRow) + ";1H" + image("a=T,f=24,s=1,v=1,c=3,q=2,r=" + size, solid(1, 1, red)) + "\r\nend");
					const int last = static_cast<int>(t->screenText().split('\n').indexOf(QStringLiteral("end")));
					QVERIFY2(last > 0, size.constData());
					QCOMPARE(paintedAt(t.get(), 2, last - 1), red);
					QVERIFY2(paintedAt(t.get(), 2, last) != red, size.constData());
					write("\x1b_Ga=d,d=A,q=2\x1b\\\x1b[2J");
				}
				// One that leaves the cursor alone scrolls nothing.
				write("\x1b[H\x1b[2Jtop\x1b[1000;1H" + image("a=T,C=1,f=24,s=1,v=1,c=3,q=2,r=200", solid(1, 1, red)));
				QVERIFY(t->screenText().startsWith(QStringLiteral("top")));
			}
		}
	}

	void imagesScrollOffTheAlternateScreen() {
		const auto red = QColor(200, 0, 0);
		const auto put = [&](int row, int col, const QByteArray& rows, const QByteArray& more = {}) {
			return "\x1b[" + QByteArray::number(row) + ";" + QByteArray::number(col) + "H" + image("a=T,f=24,s=1,v=1,c=3,q=2,r=" + rows + more, solid(1, 1, red));
		};
		const auto scroll = [](int lines) { return "\x1b[1000;1H" + QByteArray(lines, '\n'); };
		const auto shown = [](TestItem* t) {
			painted(t);
			return t->imagesPainted();
		};
		for (const int col: {0, 4}) {
			const auto t = make("sleep 30");
			const int rows = t->rows();
			t->writeToTerminal("\x1b[?1049h" + put(4, col + 1, "3"));
			QCOMPARE(paintedAt(t.get(), col, 3), red);
			t->writeToTerminal(scroll(5)); // its last row is the first on screen
			QCOMPARE(paintedAt(t.get(), col, 0), red);
			QVERIFY(paintedAt(t.get(), col, 1) != red);
			t->writeToTerminal(scroll(1));
			QCOMPARE(shown(t.get()), size_t(0));
			t->writeToTerminal(scroll(200));
			QCOMPARE(shown(t.get()), size_t(0));
			// Another image does not bring it back.
			t->writeToTerminal(put(8, 10, "2"));
			QCOMPARE(shown(t.get()), size_t(1));
			QVERIFY(paintedAt(t.get(), col, 0) != red);
			t->writeToTerminal("\x1b_Ga=d,d=A,q=2\x1b\\");

			// Higher than the screen: what follows is below, and it leaves too.
			for (const int height: {rows + 3, 3 * rows}) {
				t->writeToTerminal(put(6, col + 1, QByteArray::number(height)) + "\r\nend");
				QCOMPARE(paintedAt(t.get(), col, 0), red);
				QCOMPARE(paintedAt(t.get(), col, rows - 2), red);
				QVERIFY(paintedAt(t.get(), col, rows - 1) != red);
				t->writeToTerminal(scroll(rows - 2));
				QCOMPARE(paintedAt(t.get(), col, 0), red);
				QVERIFY(paintedAt(t.get(), col, 1) != red);
				t->writeToTerminal(scroll(1));
				QCOMPARE(shown(t.get()), size_t(0));
				t->writeToTerminal("\x1b_Ga=d,d=A,q=2\x1b\\");
			}

			// One image in two places without IDs for them: each leaves on its own.
			t->writeToTerminal(put(3, col + 1, "1", ",i=5") + "\x1b[6;" + QByteArray::number(col + 1) + "H\x1b_Ga=p,i=5,c=3,r=1,q=2\x1b\\" + scroll(4));
			QCOMPARE(paintedAt(t.get(), col, 1), red);
			QVERIFY(paintedAt(t.get(), col, 0) != red);
			t->writeToTerminal(scroll(2));
			QCOMPARE(shown(t.get()), size_t(0));
			t->writeToTerminal("\x1b_Ga=d,d=A,q=2\x1b\\");

			// One that covers the screen from the first cell on, sent again and again under one ID.
			t->writeToTerminal("\x1b[2J");
			for (int i = 0; i < 3; i++) {
				t->writeToTerminal(put(1, 1, QByteArray::number(rows), ",C=1,i=7"));
				QCOMPARE(shown(t.get()), size_t(1));
				QCOMPARE(paintedAt(t.get(), 0, rows - 1), red);
			}
			// It stays in a smaller and a larger window, until the program draws it anew.
			t->setSize({500, 200});
			QCOMPARE(paintedAt(t.get(), 0, 0), red);
			t->setSize({640, 320});
			QCOMPARE(paintedAt(t.get(), 0, 0), red);
			t->writeToTerminal(scroll(rows));
			QCOMPARE(shown(t.get()), size_t(0));
			t->setSize({500, 200});
			QCOMPARE(shown(t.get()), size_t(0));
			t->setSize({640, 320});
			QCOMPARE(shown(t.get()), size_t(0));
			t->writeToTerminal(put(1, 1, "2", ",C=1,i=7"));
			QCOMPARE(paintedAt(t.get(), 0, 0), red);
			t->writeToTerminal("\x1b[?1049l");
			QCOMPARE(shown(t.get()), size_t(0));
		}
	}

	void laterImagesAreOnTop() {
		const auto t = make("sleep 30");
		// Without IDs, as mpv sends the frames of a video.
		for (int i = 1; i <= 40; i++) {
			t->writeToTerminal("\x1b[H" + image("a=T,C=1,f=24,s=1,v=1,c=3,r=2,q=2", solid(1, 1, {i, 0, 0})));
			QCOMPARE(paintedAt(t.get(), 0, 0), QColor(i, 0, 0));
			QCOMPARE(t->imagesPainted(), size_t(1)); // those below are hidden
		}
		// A smaller or see-through one hides nothing.
		t->writeToTerminal("\x1b[H" + image("a=T,C=1,f=24,s=1,v=1,c=1,r=1,q=2", solid(1, 1, {0, 99, 0})));
		QCOMPARE(paintedAt(t.get(), 0, 0), QColor(0, 99, 0));
		QCOMPARE(paintedAt(t.get(), 1, 0), QColor(40, 0, 0));
		t->writeToTerminal("\x1b[H" + image("a=T,C=1,f=32,s=1,v=1,c=3,r=2,q=2", QByteArray("\0\0\0\0", 4)));
		QCOMPARE(paintedAt(t.get(), 1, 0), QColor(40, 0, 0));
		// The ID counts, not the order.
		t->writeToTerminal("\x1b_Ga=d,d=A,q=2\x1b\\\x1b[H" + image("a=T,C=1,i=9,f=24,s=1,v=1,c=3,r=2,q=2", solid(1, 1, {0, 0, 9})));
		t->writeToTerminal("\x1b[H" + image("a=T,C=1,i=3,f=24,s=1,v=1,c=3,r=2,q=2", solid(1, 1, {0, 0, 3})));
		QCOMPARE(paintedAt(t.get(), 0, 0), QColor(0, 0, 9));
	}

	void imageFormats() {
		const auto t = make("sleep 30");
		QImage source(8, 8, QImage::Format_ARGB32);
		source.fill(QColor(10, 20, 230));
		QByteArray png;
		QBuffer buffer(&png);
		buffer.open(QIODevice::WriteOnly);
		QVERIFY(source.save(&buffer, "PNG"));
		const auto at = [&](const QByteArray& seq) {
			t->writeToTerminal("\x1b_Ga=d,d=A,q=2\x1b\\\x1b[H" + seq);
			return paintedAt(t.get(), 0, 0);
		};
		QCOMPARE(at(image("a=T,f=100,c=2,r=1,q=2", png)), QColor(10, 20, 230));
		const auto before = at({});
		QCOMPARE(at(image("a=T,f=32,s=1,v=1,c=2,r=1,q=2", QByteArray("\x01\x02\x03\x00", 4))), before); // see-through
		QCOMPARE(at(image("a=T,f=100,c=2,r=1,q=2", "not a png")), before);

		// As a file, and as a temporary one, which the terminal deletes.
		QTemporaryDir dir;
		QFile file(dir.filePath("image.png"));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(png);
		file.close();
		QCOMPARE(at(image("a=T,f=100,t=f,c=2,r=1,q=2", file.fileName().toUtf8())), QColor(10, 20, 230));
		const auto temp = dir.filePath("tty-graphics-protocol.png");
		QVERIFY(file.copy(temp));
		QCOMPARE(at(image("a=T,f=100,t=t,c=2,r=1,q=2", temp.toUtf8())), QColor(10, 20, 230));
		QVERIFY(!QFile::exists(temp));
		QVERIFY(file.exists());
	}

	void largeImagesShrinkSmoothly() {
		const auto t = make("sleep 30");
		// Columns in black and white, one pixel wide: gray from afar.
		QByteArray data;
		for (int i = 0; i < 512 * 512; i++) data += i % 2 ? QByteArray(3, '\xff') : QByteArray(3, '\0');
		t->writeToTerminal(image("a=T,f=24,s=512,v=512,c=4,r=2,q=2", data));
		const auto color = paintedAt(t.get(), 1, 0);
		QVERIFY2(color.red() > 110 && color.red() < 145, qPrintable(color.name()));
	}

	void imagePlaceholdersAreNotText() {
		const auto t = make("sleep 30");
		const auto cell = QString::fromUcs4(U"\U0010EEEE");
		const auto row = [&](char32_t mark) { return (cell + QString::fromUcs4(&mark, 1)).toUtf8() + (cell + cell).toUtf8(); };
		const int w = static_cast<int>(3 * t->cellWidth());
		const int h = static_cast<int>(2 * t->cellHeight()); // keeps its shape, so this fills the cells
		t->writeToTerminal(image(QString("a=T,U=1,i=42,f=24,s=%1,v=%2,c=3,r=2,q=2").arg(w).arg(h).toUtf8(), solid(w, h, {200, 100, 0})));
		t->writeToTerminal("\x1b[Habc\r\n\x1b[38;5;42m" + row(0x0305) + "\x1b[39mx\r\n\x1b[38;5;42m" + row(0x030D) + "\x1b[39m\r\nend");
		for (int y = 1; y <= 2; y++) {
			for (int x = 0; x < 3; x++) QCOMPARE(paintedAt(t.get(), x, y), QColor(200, 100, 0));
		}
		QCOMPARE(t->screenText().trimmed(), QString("abc\n   x\n\nend"));
		t->selectAll();
		QCOMPARE(t->selectedText().trimmed(), QString("abc\nx\n\nend"));
	}

	void imagesCanBeOff() {
		const auto t = make("sleep 30");
		const auto red = QColor(200, 0, 0);
		const auto show = image("a=T,C=1,f=24,s=1,v=1,c=2,r=1,q=2", solid(1, 1, red));
		t->writeToTerminal(show);
		QCOMPARE(paintedAt(t.get(), 0, 0), red);
		t->setImageMemory(0);
		QVERIFY(paintedAt(t.get(), 0, 0) != red); // those there are go too
		t->writeToTerminal(show);
		QVERIFY(paintedAt(t.get(), 0, 0) != red);
		t->writeToTerminal("\x1b[?1049h\x1b[H" + show); // the full-screen view as well
		QVERIFY(paintedAt(t.get(), 0, 0) != red);
		t->setImageMemory(320);
		t->writeToTerminal(show);
		QCOMPARE(paintedAt(t.get(), 0, 0), red);
	}

	// More than the 10 MB the library allows by itself, in the full-screen view too.
	void imageMemoryAppliesToBothScreens() {
		const auto t = make("sleep 30");
		const auto big = solid(2400, 2000, {0, 200, 0}); // 14 MB
		for (const auto* screen: {"", "\x1b[?1049h"}) {
			t->writeToTerminal(QByteArray(screen) + "\x1b[H");
			for (qsizetype at = 0; at < big.size(); at += 3000000) {
				const auto more = QByteArray(at + 3000000 < big.size() ? "m=1" : "m=0");
				t->writeToTerminal(image((at == 0 ? "a=T,f=24,s=2400,v=2000,c=2,r=1,q=2," : "q=2,") + more, big.mid(at, 3000000)));
			}
			QCOMPARE(paintedAt(t.get(), 0, 0), QColor(0, 200, 0));
		}
	}

	void answersWhetherItShowsImages() {
		QTemporaryDir dir;
		const auto out = dir.filePath("out");
		const auto t = make(QString("stty raw -echo; printf '\\033_Gi=31,s=1,v=1,a=q,t=d,f=24;AAAA\\033\\\\\\033[16t\\033[14t'; sleep 1; "
		                            "dd bs=200 count=1 2>/dev/null > %1; stty size > /dev/null; sleep 30").arg(out));
		const auto answer = [&] {
			QFile f(out);
			return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
		};
		QTRY_VERIFY_WITH_TIMEOUT(answer().contains("t"), 5000);
		QVERIFY(answer().contains("\x1b_Gi=31;OK\x1b\\"));
		const auto cell = QString("\x1b[6;%1;%2t").arg(t->cellHeight()).arg(t->cellWidth()).toUtf8();
		QVERIFY2(answer().contains(cell), answer().toPercentEncoding());
	}

	void animatesImages() {
		const auto t = make("sleep 30");
		const QColor red(200, 0, 0), green(0, 200, 0);
		t->writeToTerminal(image("a=T,i=5,f=24,s=1,v=1,c=2,r=1,q=2", solid(1, 1, red)));
		t->writeToTerminal(image("a=f,i=5,f=24,s=1,v=1,z=60,q=2", solid(1, 1, green)));
		t->writeToTerminal("\x1b_Ga=a,i=5,r=1,z=60,q=2\x1b\\\x1b_Ga=a,i=5,s=3,v=1,q=2\x1b\\");
		QTRY_COMPARE_WITH_TIMEOUT(paintedAt(t.get(), 0, 0), green, 2000);
		QTRY_COMPARE_WITH_TIMEOUT(paintedAt(t.get(), 0, 0), red, 2000);
		QTRY_COMPARE_WITH_TIMEOUT(paintedAt(t.get(), 0, 0), green, 2000);
	}

	void clearingRemovesImages() {
		const auto t = make("printf 'text'; sleep 30");
		QTRY_VERIFY(t->screenText().contains("text"));
		t->writeToTerminal("\r\n" + image("a=T,f=24,s=1,v=1,c=2,r=2,q=2", solid(1, 1, {200, 0, 0})));
		QCOMPARE(paintedAt(t.get(), 0, 1), QColor(200, 0, 0));
		t->clearScreen();
		const auto img = painted(t.get());
		for (int y = 0; y < img.height(); y += 4) QVERIFY(img.pixelColor(3, y) != QColor(200, 0, 0));
	}

	void restartEndsAHalfSentImage() {
		const auto t = make("printf '\\033_Ga=T,f=24,s=1,v=2,c=2,r=1,m=1;AAAA\\033\\\\'; exit 3");
		QTRY_VERIFY(t->property("ended").toBool());
		t->restart();
		t->writeToTerminal("\x1b[H" + image("a=T,f=24,s=1,v=1,c=2,r=1,q=2", solid(1, 1, {0, 200, 0})));
		QCOMPARE(paintedAt(t.get(), 0, 0), QColor(0, 200, 0));
	}

private:
	// The background painted in the middle of a cell.
	static QColor paintedAt(TestItem* t, int col, int row) {
		QImage img(t->size().toSize(), QImage::Format_ARGB32);
		QPainter painter(&img);
		t->paint(&painter);
		painter.end();
		return img.pixelColor(cellCenter(t, col, row).toPoint());
	}
private slots:


	// Steps through a program that waits for Enter between its writes ("ready" shows first).
	static std::unique_ptr<TestItem> stepper(const QString& script) {
		auto t = make("stty -echo; printf '\\033[?25l\\033[5Hready\\033[H'; read x; " + script + "; sleep 5");
		t->setBackground(QColor(0, 0, 0));
		[&] { QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000); }();
		return t;
	}

	void aHeldFrameShowsOnlyWhenItIsFinished() {
		auto t = stepper("printf '\\033[?2026h\\033[H\\033[48;2;0;0;200m    \\033[0m half'; read x; printf '\\033[?2026l done'");
		QCOMPARE(paintedAt(t.get(), 1, 0), QColor(0, 0, 0));
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("half"), 3000);
		QCOMPARE(paintedAt(t.get(), 1, 0), QColor(0, 0, 0));
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("done"), 3000);
		QCOMPARE(paintedAt(t.get(), 1, 0), QColor(0, 0, 200));
	}

	// The end of a frame and the start of the next one in a single write.
	void aFinishedFrameShowsWhileTheNextIsHeld() {
		auto t = stepper("printf '\\033[?2026h\\033[H\\033[48;2;0;0;200m    \\033[?2026l\\033[?2026h\\033[H\\033[48;2;0;200;0m    \\033[0m half'");
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("half"), 3000);
		QCOMPARE(paintedAt(t.get(), 1, 0), QColor(0, 0, 200));
	}

	void aFrameThatIsNeverFinishedShowsAfterAWhile() {
		auto t = stepper("printf '\\033[?2026h\\033[H\\033[48;2;0;0;200m    \\033[0m half'; read x; printf '\\033[?2026h\\033[H\\033[48;2;0;200;0m    \\033[0m next'");
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("half"), 3000);
		QCOMPARE(paintedAt(t.get(), 1, 0), QColor(0, 0, 0));
		QTRY_COMPARE_WITH_TIMEOUT(paintedAt(t.get(), 1, 0), QColor(0, 0, 200), 3000);
		// The next hold works as usual.
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("next"), 3000);
		QCOMPARE(paintedAt(t.get(), 1, 0), QColor(0, 0, 200));
	}

	void resizingEndsAHold() {
		auto t = stepper("printf '\\033[?2026h\\033[H\\033[48;2;0;0;200m    \\033[0m half'");
		t->sendText("\n");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("half"), 3000);
		t->setWidth(500);
		QCOMPARE(paintedAt(t.get(), 1, 0), QColor(0, 0, 200));
	}

	// ---- search ----

	static std::unique_ptr<TestItem> fruit() {
		auto t = make("printf 'apple 1\\nbanana\\napple 2\\nApple 3\\npineapple\\n'; sleep 5");
		[&] { QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("pineapple"), 3000); }();
		return t;
	}

	void searchStartsAtTheNewestAndStepsUpward() {
		auto t = fruit();
		QSignalSpy changed(t.get(), &TerminalItem::searchChanged);
		t->search("apple", false, false, false);
		QCOMPARE(t->searchMatchCount(), 4);
		QCOMPARE(t->searchCurrent(), 1); // "pineapple", the newest
		QVERIFY(!changed.isEmpty());
		t->findNext();
		QCOMPARE(t->searchCurrent(), 2); // "Apple 3", one line up
		t->findNext();
		t->findNext();
		QCOMPARE(t->searchCurrent(), 4); // the oldest
		t->findNext();
		QCOMPARE(t->searchCurrent(), 1); // wraps around to the newest
		t->findPrevious();
		QCOMPARE(t->searchCurrent(), 4); // and back
		t->endSearch();
		QCOMPARE(t->searchMatchCount(), 0);
		QCOMPARE(t->searchCurrent(), 0);
	}

	void searchOptions() {
		auto t = fruit();
		t->search("Apple", true, false, false);
		QCOMPARE(t->searchMatchCount(), 1); // case sensitive
		t->search("apple", false, true, false);
		QCOMPARE(t->searchMatchCount(), 3); // whole word: not inside "pineapple"
		t->search("app", false, true, false);
		QCOMPARE(t->searchMatchCount(), 0);
		t->search("apple [12]", false, false, true);
		QCOMPARE(t->searchMatchCount(), 2); // regular expression
		t->search("^apple", false, false, true);
		QCOMPARE(t->searchMatchCount(), 3); // ^ is the start of each line
		t->search("apple [12]", false, false, false);
		QCOMPARE(t->searchMatchCount(), 0); // without regex, [12] is plain text
		t->search("(", false, false, true);
		QVERIFY(t->searchInvalid());
		QCOMPARE(t->searchMatchCount(), 0);
		t->search("(", false, false, false);
		QVERIFY(!t->searchInvalid());
	}

	void searchScrollsToMatchesInHistory() {
		auto t = make("seq 1 100; echo needle; seq 1 200; sleep 5", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("200"), 3000);
		QCOMPARE(t->scrollOffset(), 0);
		QSignalSpy scrolled(t.get(), &TerminalItem::scrolledByUser);
		t->search("needle", false, false, false);
		QCOMPARE(t->searchMatchCount(), 1);
		// "needle" is line 100 counted from 0; the view's top line is history minus the offset.
		const int top = t->scrollbackCount() - t->scrollOffset();
		QVERIFY2(top <= 100 && 100 < top + t->rows(), qPrintable(QString::number(top)));
		QVERIFY(!scrolled.isEmpty()); // the scrollbar shows where the view went
	}

	void searchFindsTextAcrossAWrappedLine() {
		const QString line = "0123456789abcdefghij0123456789ABCDEFGHIJ0123456789";
		auto t = make("printf '" + line + "\\n'; sleep 5", 240, 200);
		QVERIFY(t->columns() < 40);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ABCDEFGHIJ"), 3000);
		t->search(line.mid(15, 30), false, false, false);
		QCOMPARE(t->searchMatchCount(), 1);
	}

	void searchFollowsNewOutput() {
		auto t = make("printf 'hit\\n'; sleep 0.6; printf 'hit\\n'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("hit"), 3000);
		t->search("hit", false, false, false);
		QCOMPARE(t->searchMatchCount(), 1);
		QTRY_COMPARE_WITH_TIMEOUT(t->searchMatchCount(), 2, 3000);
	}

	void searchKeepsItsMatchesWhenOldHistoryIsDropped() {
		auto t = make("echo needle; seq 1 30; sleep 0.6; seq 1 100; sleep 5", 640, 100);
		t->setScrollbackLines(40);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("30"), 3000);
		t->search("needle", false, false, false);
		QCOMPARE(t->searchMatchCount(), 1);
		// The second batch pushes "needle" out of the 40 lines of history.
		QTRY_COMPARE_WITH_TIMEOUT(t->searchMatchCount(), 0, 3000);
	}

	void searchEndsWhenAFullScreenAppStarts() {
		auto t = make("printf 'hit\\n'; sleep 0.6; printf '\\033[?1049h'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("hit"), 3000);
		t->search("hit", false, false, false);
		QCOMPARE(t->searchMatchCount(), 1);
		QTRY_COMPARE_WITH_TIMEOUT(t->searchMatchCount(), 0, 3000);
		QVERIFY(t->altScreen());
	}

	// Only what shows is found there, and the matches follow what the program draws.
	void searchInAFullScreenProgram() {
		auto t = make("printf 'hit\\n'; sleep 0.3; printf '\\033[?1049h\\033[Hhit one\\r\\nhit two'; sleep 1; printf '\\033[H\\033[2J\\033[4;1Ha hit'; sleep 1; printf '\\033[?1049l'; sleep 5");
		t->setBackground(QColor(0, 0, 0));
		t->setCurrentMatchColor(QColor(0, 200, 0));
		QSignalSpy switched(t.get(), &TerminalItem::scrollChanged);
		QTRY_VERIFY_WITH_TIMEOUT(t->altScreen() && t->screenText().contains("two") && !switched.isEmpty(), 3000);
		auto colorAt = [&](int col, int row) {
			QImage img(t->size().toSize(), QImage::Format_ARGB32);
			QPainter painter(&img);
			t->paint(&painter);
			painter.end();
			return img.pixelColor(int(col * t->cellWidth()) + 1, int(row * t->cellHeight()) + 1).name();
		};
		const QString current = QColor(0, 200, 0).name();
		t->search("hit", false, false, false);
		QCOMPARE(t->searchMatchCount(), 2);
		QCOMPARE(colorAt(0, 1), current);
		t->findNext();
		QCOMPARE(t->searchCurrent(), 2);
		QCOMPARE(colorAt(0, 0), current);
		QTRY_COMPARE_WITH_TIMEOUT(t->searchMatchCount(), 1, 3000);
		QCOMPARE(colorAt(2, 3), current);
		QVERIFY(colorAt(0, 0) != current);
		QTRY_VERIFY_WITH_TIMEOUT(!t->altScreen(), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(t->searchMatchCount(), 0, 3000); // the program ended
		t->search("hit", false, false, false);
		QCOMPARE(t->searchMatchCount(), 1);
	}

	void searchMarksShowWhereMatchesAre() {
		// 100 lines of history plus the screen; "hit" on line 0 and line 50.
		auto t = make("echo hit; seq 1 49; echo hit; seq 1 200; sleep 5", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("200"), 3000);
		t->search("hit", false, false, false);
		const auto marks = t->searchMarks();
		QCOMPARE(marks.size(), 2);
		const qreal total = t->scrollbackCount() + t->rows();
		QCOMPARE(marks[0], 0.0);
		QVERIFY(qAbs(marks[1] - 50 / total) < 1e-9);
		QCOMPARE(t->searchCurrentMark(), marks[1]); // the newest is current

		t->selectMatchAt(0.01); // a click near the top mark
		QCOMPARE(t->searchCurrentMark(), marks[0]);
		QCOMPARE(t->searchCurrent(), 2);
		QCOMPARE(t->scrollOffset(), t->scrollbackCount()); // scrolled to the top

		t->endSearch();
		QVERIFY(t->searchMarks().isEmpty());
		QCOMPARE(t->searchCurrentMark(), -1.0);
	}

	void searchMarksMergeMatchesThatShareAPlace() {
		auto t = make("for i in $(seq 1 3000); do echo hit; done; sleep 5", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollbackCount() > 2900, 5000);
		t->search("hit", false, false, false);
		QVERIFY(t->searchMatchCount() > 2900);
		QVERIFY(t->searchMarks().size() < t->searchMatchCount()); // several lines per mark
		QVERIFY(t->searchMarks().size() > 100);
	}

	void paintsMatchesAndTheCurrentOne() {
		auto t = make("printf 'xx\\nxx\\n'; sleep 5");
		t->setBackground(QColor(0, 0, 0));
		t->setMatchColor(QColor(200, 0, 0));
		t->setCurrentMatchColor(QColor(0, 200, 0));
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().count("xx") == 2, 3000);
		t->search("xx", false, false, false);
		QCOMPARE(t->searchCurrent(), 1);

		QImage img(t->size().toSize(), QImage::Format_ARGB32);
		QPainter painter(&img);
		t->paint(&painter);
		painter.end();

		auto corner = [&](int col, int row) { return QPoint(int(col * t->cellWidth()) + 1, int(row * t->cellHeight()) + 1); };
		QCOMPARE(img.pixelColor(corner(0, 0)).name(), QColor(200, 0, 0).name()); // a match
		QCOMPARE(img.pixelColor(corner(1, 1)).name(), QColor(0, 200, 0).name()); // the current one, the newest
		QCOMPARE(img.pixelColor(corner(2, 1)).name(), QColor(0, 0, 0).name());   // not a match
	}

	void findsUrlsInTheText() {
		auto t = make("printf 'go https://example.org/x?a=1. now\\n'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("now"), 3000);
		QCOMPARE(t->linkAt(textAt(t.get(), "example").x(), textAt(t.get(), "example").y()), QString("https://example.org/x?a=1"));
		QCOMPARE(t->linkAt(textAt(t.get(), "https").x(), textAt(t.get(), "https").y()), QString("https://example.org/x?a=1"));
		QCOMPARE(t->linkAt(textAt(t.get(), "go").x(), textAt(t.get(), "go").y()), QString());
		QCOMPARE(t->linkAt(textAt(t.get(), "now").x(), textAt(t.get(), "now").y()), QString());
		QCOMPARE(t->linkAt(textAt(t.get(), "1. now", 1).x(), textAt(t.get(), "1. now", 1).y()), QString()); // the full stop
	}

	void findsHyperlinksProgramsSet() {
		auto t = make("printf 'see \\033]8;;https://example.org/target\\033\\\\the docs\\033]8;;\\033\\\\ here\\n'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("here"), 3000);
		const auto docs = textAt(t.get(), "docs");
		QCOMPARE(t->linkAt(docs.x(), docs.y()), QString("https://example.org/target"));
		const auto the = textAt(t.get(), "the");
		QCOMPARE(t->linkAt(the.x(), the.y()), QString("https://example.org/target"));
		const auto here = textAt(t.get(), "here");
		QCOMPARE(t->linkAt(here.x(), here.y()), QString());
	}

	void findsFilesInTheText() {
		QTemporaryDir dir;
		QVERIFY(QDir(dir.path()).mkdir("src"));
		QFile file(dir.filePath("src/foo.cpp"));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("int x;\n");
		file.close();
		UrlCatcher catcher({"file"});
		auto t = make("cd " + dir.path() + "; mkfifo pipe; printf 'src/foo.cpp:42:7: error\\nsrc/none.cpp pipe\\n'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("pipe"), 3000);
		const auto at = textAt(t.get(), "foo");
		QCOMPARE(t->linkAt(at.x(), at.y()), file.fileName());
		QCOMPARE(t->linkAt(textAt(t.get(), "42").x(), at.y()), QString());
		for (const auto* text: {"none", "pipe", "error"}) QCOMPARE(t->linkAt(textAt(t.get(), text).x(), textAt(t.get(), text).y()), QString());
		mouse(t.get(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::ControlModifier);
		mouse(t.get(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::ControlModifier);
		QCOMPARE(catcher.urls, QList<QUrl> {QUrl::fromLocalFile(file.fileName())});
		QVERIFY(!t->canOpenLink(dir.filePath("gone")));
	}

	// Files of another machine: the same name here is a different file.
	void findsNoFilesOverSsh() {
		QTemporaryDir dir;
		QVERIFY(QFile::copy(QStandardPaths::findExecutable("sleep"), dir.filePath("ssh")));
		auto t = make("echo /etc/passwd; " + dir.filePath("ssh") + " 5; true");
		QTRY_VERIFY_WITH_TIMEOUT(t->runningCommands().contains("ssh"), 3000);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("passwd"), 3000);
		const auto at = textAt(t.get(), "passwd");
		QCOMPARE(t->linkAt(at.x(), at.y()), QString());
	}

	void followsAUrlAcrossWrappedRows() {
		const QString url = "https://example.org/a/very/long/path/that/wraps/over/rows";
		auto t = make("printf '" + url + "\\n'; sleep 5", 240, 200);
		QVERIFY(t->columns() < url.size());
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("rows"), 3000);
		const auto start = cellCenter(t.get(), 2, 0);
		const auto rest = textAt(t.get(), "rows");
		QVERIFY(rest.y() > start.y());
		QCOMPARE(t->linkAt(start.x(), start.y()), url);
		QCOMPARE(t->linkAt(rest.x(), rest.y()), url);
	}

	void ctrlClickOpensALinkAndAPlainClickDoesNot() {
		UrlCatcher catcher({"https"});
		auto t = make("printf 'open https://example.org/ctrl now\\n'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("now"), 3000);
		const auto at = textAt(t.get(), "example");

		click(t.get(), at);
		QVERIFY(catcher.urls.isEmpty());
		click(t.get(), at, Qt::ControlModifier);
		QCOMPARE(catcher.urls, QList<QUrl> {QUrl("https://example.org/ctrl")});
		QVERIFY(!t->hasSelection());
		// The second click of a double click does not open it again.
		click(t.get(), at, Qt::ControlModifier);
		QCOMPARE(catcher.urls.size(), 1);

		// Ctrl+click beside a link is an ordinary click.
		click(t.get(), textAt(t.get(), "now"), Qt::ControlModifier);
		QCOMPARE(catcher.urls.size(), 1);
	}

	void middleClickScrollsTowardsThePointer() {
		auto t = make("seq 500; sleep 9");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("500"), 3000);
		const QPointF start(200, 160);
		mouse(t.get(), QEvent::MouseButtonPress, start, Qt::MiddleButton);
		QVERIFY(!t->middleScrolling()); // pastes by default
		mouse(t.get(), QEvent::MouseButtonRelease, start, Qt::MiddleButton);
		t->setMiddleClick("scroll");

		// A click leaves it on.
		mouse(t.get(), QEvent::MouseButtonPress, start, Qt::MiddleButton);
		mouse(t.get(), QEvent::MouseButtonRelease, start, Qt::MiddleButton);
		QVERIFY(t->middleScrolling());
		QCOMPARE(t->scrollOrigin(), start);
		QCOMPARE(t->cursor().shape(), Qt::SizeVerCursor);
		hover(t.get(), start + QPointF(100, 10)); // still too close
		QTest::qWait(150);
		QCOMPARE(t->scrollOffset(), 0);
		hover(t.get(), start - QPointF(0, 140));
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollOffset() > 5, 3000);
		hover(t.get(), start + QPointF(0, 140));
		QTRY_COMPARE_WITH_TIMEOUT(t->scrollOffset(), 0, 5000);

		// The click that ends it does nothing else.
		click(t.get(), start);
		QVERIFY(!t->middleScrolling());
		QVERIFY(!t->hasSelection());
		QVERIFY(t->cursor().shape() != Qt::SizeVerCursor);

		// Dragged with the button down, it ends when the button is let go.
		mouse(t.get(), QEvent::MouseButtonPress, start, Qt::MiddleButton);
		mouse(t.get(), QEvent::MouseMove, start - QPointF(0, 140), Qt::MiddleButton);
		QTRY_VERIFY_WITH_TIMEOUT(t->scrollOffset() > 5, 3000);
		mouse(t.get(), QEvent::MouseButtonRelease, start - QPointF(0, 140), Qt::MiddleButton);
		QVERIFY(!t->middleScrolling());

		mouse(t.get(), QEvent::MouseButtonPress, start, Qt::MiddleButton);
		mouse(t.get(), QEvent::MouseButtonRelease, start, Qt::MiddleButton);
		wheel(t.get(), 120);
		QVERIFY(!t->middleScrolling());
	}

	void keysEndMiddleScrolling() {
		auto t = make("seq 200; stty -icanon -echo; head -c1 | od -An -tx1; sleep 9");
		t->setMiddleClick("scroll");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("200"), 3000);
		const QPointF start(200, 160);
		for (const int k: {Qt::Key_Escape, Qt::Key_A}) {
			mouse(t.get(), QEvent::MouseButtonPress, start, Qt::MiddleButton);
			mouse(t.get(), QEvent::MouseButtonRelease, start, Qt::MiddleButton);
			QVERIFY(t->middleScrolling());
			key(t.get(), k, Qt::NoModifier, k == Qt::Key_A ? "a" : "\x1b");
			QVERIFY(!t->middleScrolling());
		}
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains(" 61"), 3000); // only the a arrived
	}

	void middleClickInFullScreenProgramsDoesNotScroll() {
		auto t = make("seq 200; printf '\\033[?1049hfull'; sleep 9");
		t->setMiddleClick("scroll");
		QTRY_VERIFY_WITH_TIMEOUT(t->altScreen() && t->screenText().contains("full"), 3000);
		QSignalSpy scrolling(t.get(), &TerminalItem::middleScrollingChanged);
		mouse(t.get(), QEvent::MouseButtonPress, {200, 160}, Qt::MiddleButton);
		mouse(t.get(), QEvent::MouseButtonRelease, {200, 160}, Qt::MiddleButton);
		QCOMPARE(scrolling.count(), 0);
	}

	void middleClickOpensLinks() {
		UrlCatcher catcher({"https"});
		auto t = make("seq 200; echo see https://example.org/a now; sleep 9");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("now"), 3000);
		const auto middleClick = [&t](const QString& text) {
			mouse(t.get(), QEvent::MouseButtonPress, textAt(t.get(), text), Qt::MiddleButton);
			mouse(t.get(), QEvent::MouseButtonRelease, textAt(t.get(), text), Qt::MiddleButton);
		};
		middleClick("example");
		QCOMPARE(catcher.urls.size(), 0); // pastes by default
		t->setMiddleClick("scroll");
		middleClick("example");
		QCOMPARE(catcher.urls, QList<QUrl> {QUrl("https://example.org/a")});
		QVERIFY(!t->middleScrolling());
		middleClick("now");
		QVERIFY(t->middleScrolling());
		middleClick("example"); // ends it
		QVERIFY(!t->middleScrolling());
		QCOMPARE(catcher.urls.size(), 1);
		t->setLinkClick("off");
		middleClick("example");
		QVERIFY(t->middleScrolling());
	}

	void linkClickSettingChangesHowLinksOpen() {
		UrlCatcher catcher({"https"});
		auto t = make("printf 'a https://example.org/one b https://example.org/two c\\n'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains(" c"), 3000);
		const auto one = textAt(t.get(), "one");
		const auto two = textAt(t.get(), "two");

		t->setLinkClick("click");
		click(t.get(), one);
		QCOMPARE(catcher.urls, QList<QUrl> {QUrl("https://example.org/one")});
		// Dragging from a link selects instead.
		mouse(t.get(), QEvent::MouseButtonPress, two, Qt::LeftButton);
		QMouseEvent move(QEvent::MouseMove, two + QPointF(t->cellWidth() * 3, 0), two + QPointF(t->cellWidth() * 3, 0), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
		QCoreApplication::sendEvent(t.get(), &move);
		mouse(t.get(), QEvent::MouseButtonRelease, two + QPointF(t->cellWidth() * 3, 0), Qt::LeftButton);
		QVERIFY(t->hasSelection());
		QCOMPARE(catcher.urls.size(), 1);

		t->setLinkClick("off");
		click(t.get(), two, Qt::ControlModifier);
		QCOMPARE(catcher.urls.size(), 1);
		QCOMPARE(t->linkAt(two.x(), two.y()), QString());
	}

	void opensOnlyAllowedSchemes() {
		UrlCatcher catcher({"https", "ssh"});
		auto t = make("printf '\\033]8;;ssh://example.org\\033\\\\remote\\033]8;;\\033\\\\ end\\n'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("end"), 3000);
		const auto at = textAt(t.get(), "remote");
		QCOMPARE(t->linkAt(at.x(), at.y()), QString("ssh://example.org"));
		QVERIFY(!t->canOpenLink("ssh://example.org"));
		click(t.get(), at, Qt::ControlModifier);
		QVERIFY(catcher.urls.isEmpty());
		QVERIFY(!t->openLink("ssh://example.org"));
		QVERIFY(t->openLink("https://example.org/direct"));
		QCOMPARE(catcher.urls, QList<QUrl> {QUrl("https://example.org/direct")});
	}

	void appsThatTakeTheMouseNeedShiftForLinks() {
		UrlCatcher catcher({"https"});
		auto t = make("printf '\\033[?1000h\\033[?1006h'; printf 'x https://example.org/app y'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains(" y"), 3000);
		const auto at = textAt(t.get(), "example");
		click(t.get(), at, Qt::ControlModifier);
		QVERIFY(catcher.urls.isEmpty()); // went to the app
		click(t.get(), at, Qt::ControlModifier | Qt::ShiftModifier);
		QCOMPARE(catcher.urls, QList<QUrl> {QUrl("https://example.org/app")});
	}

	void hoverWithCtrlShowsTheLink() {
		auto t = make("printf 'x \\033]8;;ssh://box\\033\\\\box\\033]8;;\\033\\\\ https://example.org/hover y\\n'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains(" y"), 3000);
		const auto at = textAt(t.get(), "example");
		QSignalSpy spy(t.get(), &TerminalItem::hoveredLinkChanged);

		hover(t.get(), at);
		QCOMPARE(t->hoveredLink(), QString());
		const auto here = at + QPointF(1, 0); // moved with Ctrl down
		hover(t.get(), here, Qt::ControlModifier);
		QCOMPARE(t->hoveredLink(), QString("https://example.org/hover"));
		QVERIFY(t->hoveredLinkOpenable());
		const auto rect = t->hoveredLinkRect();
		QCOMPARE(rect.width(), 25 * t->cellWidth());
		QVERIFY(rect.contains(at));

		// Letting go of Ctrl without moving the mouse.
		QKeyEvent release(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier);
		QCoreApplication::sendEvent(t.get(), &release);
		QCOMPARE(t->hoveredLink(), QString());
		key(t.get(), Qt::Key_Control, Qt::ControlModifier);
		QCOMPARE(t->hoveredLink(), QString("https://example.org/hover"));

		// Qt Quick repeats a hover after each frame with the keys as before the last key on
		// Wayland (Ctrl down: none; Ctrl up: Ctrl). Without a move the keys from the keyboard count.
		hover(t.get(), here, Qt::NoModifier);
		QCOMPARE(t->hoveredLink(), QString("https://example.org/hover"));
		QKeyEvent up(QEvent::KeyRelease, Qt::Key_Control, Qt::ControlModifier);
		QCoreApplication::sendEvent(t.get(), &up);
		QCOMPARE(t->hoveredLink(), QString());
		hover(t.get(), here, Qt::ControlModifier);
		QCOMPARE(t->hoveredLink(), QString());
		hover(t.get(), at, Qt::ControlModifier); // a real move brings the keys along
		QCOMPARE(t->hoveredLink(), QString("https://example.org/hover"));

		const auto box = textAt(t.get(), "box");
		hover(t.get(), box, Qt::ControlModifier);
		QCOMPARE(t->hoveredLink(), QString("ssh://box"));
		QVERIFY(!t->hoveredLinkOpenable());

		QHoverEvent leave(QEvent::HoverLeave, QPointF(-1, -1), QPointF(-1, -1), box, Qt::ControlModifier);
		QCoreApplication::sendEvent(t.get(), &leave);
		QCOMPARE(t->hoveredLink(), QString());
		QVERIFY(spy.count() >= 5);
	}

	void programsChooseThePointerShape() {
		auto t = make("stty -echo; printf 'https://example.org/shape\\n\\033]22;ew-resize\\033\\\\ready'; read x; printf '\\033]22;default\\033\\\\'; read x; printf '\\033]22;text\\033\\\\'; sleep 5");
		QCOMPARE(t->cursor().shape(), Qt::IBeamCursor);
		QTRY_COMPARE_WITH_TIMEOUT(t->cursor().shape(), Qt::SizeHorCursor, 3000);
		// A link that opens keeps its hand.
		const auto at = textAt(t.get(), "example");
		hover(t.get(), at, Qt::ControlModifier);
		QCOMPARE(t->cursor().shape(), Qt::PointingHandCursor);
		hover(t.get(), at + QPointF(1, 0));
		QCOMPARE(t->cursor().shape(), Qt::SizeHorCursor);
		t->sendText("\n");
		QTRY_COMPARE_WITH_TIMEOUT(t->cursor().shape(), Qt::ArrowCursor, 3000);
		t->sendText("\n");
		QTRY_COMPARE_WITH_TIMEOUT(t->cursor().shape(), Qt::IBeamCursor, 3000);
	}

	void underlinesTheHoveredLink() {
		auto t = make("printf 'https://example.org/underlined\\n'; sleep 5");
		t->setBackground(QColor(0, 0, 0));
		t->setForeground(QColor(255, 255, 255));
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("underlined"), 3000);
		const int length = QString("https://example.org/underlined").size();

		// Whether some pixel row below the baseline is lit all along the link.
		auto underlined = [&] {
			QImage img(t->size().toSize(), QImage::Format_ARGB32);
			QPainter painter(&img);
			t->paint(&painter);
			painter.end();
			for (int y = 0; y < int(t->cellHeight()); y++) {
				bool lit = true;
				for (int x = 1; x < int(length * t->cellWidth()) - 1 && lit; x++) lit = img.pixelColor(x, y).lightness() > 60;
				if (lit) return true;
			}
			return false;
		};
		QVERIFY(!underlined());
		hover(t.get(), cellCenter(t.get(), 3, 0), Qt::ControlModifier);
		QCOMPARE(t->hoveredLink(), QString("https://example.org/underlined"));
		QVERIFY(underlined());
	}

	// Held link keys underline every link on screen, written out or set by a program (OSC 8).
	void underlinesAllLinksWhileTheKeysAreHeld() {
		auto t = make("printf 'plain text here\\nhttps://example.org/first\\n\\033]8;;https://example.org/osc\\033\\\\second\\033]8;;\\033\\\\\\n'; sleep 5");
		t->setBackground(QColor(0, 0, 0));
		t->setForeground(QColor(255, 255, 255));
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("second"), 3000);

		// Whether some pixel row in text row `row` is lit along `length` cells.
		auto underlined = [&](int row, int length) {
			QImage img(t->size().toSize(), QImage::Format_ARGB32);
			QPainter painter(&img);
			t->paint(&painter);
			painter.end();
			for (int y = int(row * t->cellHeight()); y < int((row + 1) * t->cellHeight()); y++) {
				bool lit = true;
				for (int x = 1; x < int(length * t->cellWidth()) - 1 && lit; x++) lit = img.pixelColor(x, y).lightness() > 60;
				if (lit) return true;
			}
			return false;
		};
		const int first = QString("https://example.org/first").size();
		const auto plain = cellCenter(t.get(), 1, 0); // over no link
		QVERIFY(!underlined(1, first));
		QVERIFY(!underlined(2, 6));

		hover(t.get(), plain, Qt::ControlModifier);
		QCOMPARE(t->hoveredLink(), QString());
		QVERIFY(underlined(1, first));
		QVERIFY(underlined(2, 6));

		hover(t.get(), plain + QPointF(1, 0), Qt::NoModifier);
		QVERIFY(!underlined(1, first));

		// Ctrl alone, the mouse still; key events carry the keys from before them (Wayland).
		// Where the pointer is does not matter: after going fullscreen nobody knows until it moves.
		QHoverEvent leave(QEvent::HoverLeave, QPointF(-1, -1), QPointF(-1, -1), plain, Qt::NoModifier);
		QCoreApplication::sendEvent(t.get(), &leave);
		QKeyEvent down(QEvent::KeyPress, Qt::Key_Control, Qt::NoModifier);
		QCoreApplication::sendEvent(t.get(), &down);
		QVERIFY(underlined(1, first));
		QKeyEvent up(QEvent::KeyRelease, Qt::Key_Control, Qt::ControlModifier);
		QCoreApplication::sendEvent(t.get(), &up);
		QVERIFY(!underlined(1, first));

		t->setProperty("linkUnderlineAll", false);
		hover(t.get(), plain, Qt::ControlModifier);
		QVERIFY(!underlined(1, first));
		QVERIFY(!underlined(2, 6));
	}

	// Also when the keyboard is somewhere else in the window, e.g. on its way to another tab.
	void tellsWhenCtrlComesUpInItsWindow() {
		auto t = make("sleep 2");
		QQuickWindow window;
		t->setParentItem(window.contentItem());
		QSignalSpy spy(t.get(), &TerminalItem::controlReleased);
		QKeyEvent other(QEvent::KeyRelease, Qt::Key_Shift, Qt::ControlModifier);
		QCoreApplication::sendEvent(&window, &other);
		QCOMPARE(spy.count(), 0);
		QKeyEvent release(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier);
		QCoreApplication::sendEvent(&window, &release);
		QCOMPARE(spy.count(), 1);
		t->setParentItem(nullptr);
	}

	// ---- program start ----------------------------------------------------------

	// QML sizes the item before it is in its window; the program waits for the window to show,
	// so it starts with the real size.
	void programStartsWhenTheWindowShowsWithItsSize() {
		auto t = std::make_unique<TestItem>();
		t->setFontFamily("monospace");
		t->setPaddingX(0);
		t->setPaddingY(0);
		t->setCommand("/bin/sh -c \"stty size; sleep 5\"");
		t->setSize({320, 160}); // provisional
		t->complete();
		QTest::qWait(100);
		QVERIFY(!t->running());

		QQuickWindow window;
		window.resize(800, 400);
		t->setParentItem(window.contentItem());
		t->setSize({800, 400});
		QVERIFY(!t->running()); // not shown yet
		window.show();
		QTRY_VERIFY_WITH_TIMEOUT(t->running(), 3000);
		const auto size = QStringLiteral("%1 %2").arg(t->rows()).arg(t->columns());
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains(size), 3000);

		// A terminal added to a window that was shown starts right away.
		auto second = std::make_unique<TestItem>();
		second->setCommand("sleep 5");
		second->setParentItem(window.contentItem());
		second->setSize({800, 400});
		second->complete();
		QVERIFY(second->running());
	}

	void programStartsAnywayWhenTheWindowNeverShows() {
		auto t = std::make_unique<TestItem>();
		t->setCommand("sleep 5");
		t->setSize({320, 160});
		t->complete();
		QVERIFY(!t->running());
		QTRY_VERIFY_WITH_TIMEOUT(t->running(), 3000);
	}

	void commandSplitsLikeAShell() {
		auto t = std::make_unique<TestItem>();
		t->setCommand("sh -c 'printf \"%s|%s\" one \"two words\"; sleep 3'");
		t->setSize({640, 200});
		t->complete();
		t->start();
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("one|two words"), 3000);
	}

	void tellsItsTerminfoName() {
		// XTGETTCAP "TN" (544e); the answer is DCS 1 + r 544e = <name in hex> ST.
		auto t = make("stty raw -echo; printf '\\033P+q544e\\033\\\\'; head -c 40 | tr -d '\\033'; sleep 5", 800, 200);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("1+r544E=" + QByteArray("xterm-256color").toHex().toUpper(), Qt::CaseInsensitive), 3000);
	}

	void answersWhetherItIsLightOrDark() {
		// CSI ? 996 n is answered with CSI ? 997 ; 1 n (dark) or 2 (light), by the background.
		const QString ask = "stty raw -echo; printf '\\033[?996n'; head -c 9 | tr -d '\\033'; sleep 5";
		auto dark = make(ask);
		QTRY_VERIFY_WITH_TIMEOUT(dark->screenText().contains("[?997;1n"), 3000);

		auto light = std::make_unique<TestItem>();
		light->setBackground(QColor("#f3f7f8"));
		light->setArguments({"/bin/sh", "-c", ask});
		light->setSize({640, 320});
		light->complete();
		light->start();
		QTRY_VERIFY_WITH_TIMEOUT(light->screenText().contains("[?997;2n"), 3000);
	}

	void tellsProgramsWhenLightAndDarkChange() {
		auto t = make("stty raw -echo; printf '\\033[?2031hready'; head -c 18 | tr -d '\\033'; sleep 5");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready"), 3000);
		QTest::qWait(100);
		t->setBackground(QColor("#202020")); // still dark: nothing to tell
		QTest::qWait(50);
		t->setBackground(QColor("#f3f7f8"));
		QTest::qWait(50);
		t->setBackground(QColor("#0a0f10"));
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("ready[?997;2n[?997;1n"), 3000);
	}

	void staysQuietAboutLightAndDarkUnlessAsked() {
		auto t = byteReader(1);
		t->setBackground(QColor("#f3f7f8"));
		QTest::qWait(50);
		t->sendText("x");
		QTRY_COMPARE_WITH_TIMEOUT(hexOnScreen(t.get()), QString("78"), 3000);
	}

	void environmentIdentifiesTerminal() {
		auto t = make("echo T=$TERM C=$COLORTERM; sleep 1");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("T=xterm-256color C=truecolor"), 3000);
	}
};

QTEST_MAIN(TstTerminalItem)
#include "tst_terminalitem.moc"
