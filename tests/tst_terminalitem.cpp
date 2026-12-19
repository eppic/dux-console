#include <QClipboard>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTest>

#include "terminalitem.hpp"

// Lets the test drive the QML construction steps by hand.
struct TestItem: TerminalItem {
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
		item->setCommand("/bin/sh -c \"" + shellCommand + "\"");
		item->setWorkingDirectory("/tmp");
		item->setSize({w, h});
		item->complete();
		return item;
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
		QSignalSpy spy(t.get(), &TerminalItem::exited);
		QVERIFY(spy.wait(3000));
		QCOMPARE(spy.first().first().toInt(), 7);
		QVERIFY(!t->running());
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

	void copyAllFillsBothClipboardsWithoutMarking() {
		auto t = make("seq 1 60; sleep 3", 640, 100);
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("60"), 3000);
		t->copyAll();
		QVERIFY(!t->hasSelection());
		const auto text = QGuiApplication::clipboard()->text();
		QVERIFY(text.startsWith("1\n2\n3\n"));
		QVERIFY(text.endsWith("59\n60"));
		if (QGuiApplication::clipboard()->supportsSelection())
			QCOMPARE(QGuiApplication::clipboard()->text(QClipboard::Selection), text);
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

	void noDirectoryAfterExit() {
		auto t = make("exit 0");
		QSignalSpy spy(t.get(), &TerminalItem::exited);
		QVERIFY(spy.wait(3000));
		QVERIFY(t->currentDirectory().isEmpty());
	}

	void environmentIdentifiesTerminal() {
		auto t = make("echo T=$TERM C=$COLORTERM; sleep 1");
		QTRY_VERIFY_WITH_TIMEOUT(t->screenText().contains("T=xterm-256color C=truecolor"), 3000);
	}
};

QTEST_MAIN(TstTerminalItem)
#include "tst_terminalitem.moc"
