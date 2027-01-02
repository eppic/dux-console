#include <QElapsedTimer>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>

#include "minimap.hpp"

struct TestItem: TerminalItem {
	void complete() {
		this->classBegin();
		this->componentComplete();
	}
};

// A terminal next to its minimap in a window.
struct Scene {
	QQuickWindow window;
	TestItem terminal;
	TerminalMinimap minimap;

	explicit Scene(const QString& command, qreal minimapHeight = 320) {
		this->window.resize(800, static_cast<int>(std::max(320.0, minimapHeight)));
		this->terminal.setParentItem(this->window.contentItem());
		this->terminal.setFontFamily("monospace");
		this->terminal.setPaddingX(0);
		this->terminal.setPaddingY(0);
		this->terminal.setPalette({"#000000", "#ff0000", "#00ff00"});
		this->terminal.setArguments({"/bin/sh", "-c", command});
		this->terminal.setWorkingDirectory("/tmp");
		this->terminal.setSize({640, 320});
		this->terminal.complete();
		this->terminal.start();
		this->minimap.setParentItem(this->window.contentItem());
		this->minimap.setPosition({700, 0});
		this->minimap.setSize({96, minimapHeight});
		this->minimap.setTerminal(&this->terminal);
		this->window.show();
	}

	// The picture once everything printed is in it.
	QImage image() {
		QTest::qWait(350); // longer than the pause between two readings
		this->window.grabWindow();
		return this->minimap.image();
	}
};

class TstMinimap: public QObject {
	Q_OBJECT

	static constexpr int Line = 2; // at a scale of 1

private slots:
	void drawsCharactersInTheirColors() {
		Scene s("printf 'ab \\033[31mcd\\033[0m\\n\\033[42m  \\033[0m\\nx'; sleep 5");
		QTRY_VERIFY(s.terminal.screenText().contains("x"));
		const auto image = s.image();
		const QRgb text = s.terminal.foreground().rgb();
		QCOMPARE(image.pixel(0, 0), text);
		QCOMPARE(image.pixel(1, 0), text);
		QCOMPARE(image.pixel(2, 0), 0U); // a space
		QCOMPARE(QColor(image.pixel(3, 0)), QColor("#ff0000"));
		QCOMPARE(QColor(image.pixel(4, 0)), QColor("#ff0000"));
		QCOMPARE(image.pixel(5, 0), 0U);
		QCOMPARE(image.pixel(0, 1), 0U); // the gap between lines
		QCOMPARE(QColor(image.pixel(0, Line)), QColor("#00ff00"));
		QCOMPARE(QColor(image.pixel(1, Line + 1)), QColor("#00ff00")); // backgrounds have none
		QCOMPARE(image.pixel(2, Line), 0U);
		QCOMPARE(image.pixel(0, 2 * Line), text);
	}

	void hidesInvisibleText() {
		Scene s("printf '\\033[8msecret\\033[0m\\nx'; sleep 5");
		QTRY_VERIFY(s.terminal.screenText().contains("x"));
		const auto image = s.image();
		QCOMPARE(image.pixel(0, 0), 0U);
		QVERIFY(image.pixel(0, Line) != 0U);
	}

	void wideCharactersFillBothCells() {
		Scene s("printf '\\344\\275\\240x'; sleep 5");
		QTRY_VERIFY(s.terminal.screenText().contains("x"));
		const auto image = s.image();
		QVERIFY(image.pixel(0, 0) != 0U);
		QVERIFY(image.pixel(1, 0) != 0U);
		QVERIFY(image.pixel(2, 0) != 0U);
		QCOMPARE(image.pixel(3, 0), 0U);
	}

	void sliderFollowsTheView() {
		Scene s("seq 1 60; sleep 5");
		QTRY_VERIFY(s.terminal.scrollbackCount() > 30);
		s.image();
		const int history = s.terminal.scrollbackCount();
		QCOMPARE(s.minimap.sliderHeight(), qreal(s.terminal.rows() * Line));
		QCOMPARE(s.minimap.sliderY(), qreal(history * Line)); // all of it fits
		s.terminal.setScrollOffset(history);
		QCOMPARE(s.minimap.sliderY(), 0.0);
	}

	// More lines than fit: the picture moves along, and both ends can be reached.
	void longHistoryMovesAlong() {
		Scene s("seq 1 2000; printf '\\033[31mEND\\033[0m'; sleep 5");
		QTRY_VERIFY(s.terminal.screenText().contains("END"));
		auto image = s.image();
		const int last = (s.terminal.rows() - 1) * Line;
		QCOMPARE(s.minimap.sliderY() + s.minimap.sliderHeight(), 320.0);
		QCOMPARE(QColor(image.pixel(0, static_cast<int>(s.minimap.sliderY()) + last)), QColor("#ff0000"));

		s.terminal.setScrollOffset(s.terminal.scrollbackCount());
		QCOMPARE(s.minimap.sliderY(), 0.0);
		image = s.image();
		QVERIFY(image.pixel(0, 0) != 0U); // "1", one character
		QCOMPARE(image.pixel(1, 0), 0U);
		QVERIFY(image.pixel(1, 9 * Line) != 0U); // "10"
	}

	// Rows kept from before look the same as rows read anew.
	void scrollingKeepsThePictureRight() {
		Scene s("i=0; while [ $i -lt 900 ]; do printf '%*s\\n' $((i % 50 + 1)) x; i=$((i+1)); done; printf END; sleep 5");
		QTRY_VERIFY(s.terminal.screenText().contains("END"));
		s.image();
		for (const int offset: {3, 40, 500, 470, 880, 0, 700}) {
			s.terminal.setScrollOffset(offset);
			s.window.grabWindow();
			const auto scrolled = s.minimap.image();
			TerminalMinimap fresh;
			fresh.setParentItem(s.window.contentItem());
			fresh.setSize({96, 320});
			fresh.setTerminal(&s.terminal);
			s.window.grabWindow();
			QCOMPARE(scrolled, fresh.image());
		}
	}

	void clicksAndDragsReachEveryLine() {
		Scene s("seq 1 2000; printf END; sleep 5");
		QTRY_VERIFY(s.terminal.screenText().contains("END"));
		s.image();
		const int history = s.terminal.scrollbackCount();
		const qreal travel = 320 - s.minimap.sliderHeight();
		QCOMPARE(s.minimap.offsetForSlider(0), history);
		QCOMPARE(s.minimap.offsetForSlider(-50), history);
		QCOMPARE(s.minimap.offsetForSlider(travel), 0);
		QCOMPARE(s.minimap.offsetForSlider(1000), 0);
		// Dragging to a place puts the slider there.
		s.terminal.setScrollOffset(s.minimap.offsetForSlider(100));
		QVERIFY(std::abs(s.minimap.sliderY() - 100) <= Line);
		// The line that was clicked is in the middle of the view.
		s.terminal.setScrollOffset(s.terminal.scrollbackCount());
		s.terminal.setScrollOffset(s.minimap.offsetAt(200));
		QCOMPARE(history - s.terminal.scrollOffset(), 200 / Line - s.terminal.rows() / 2);
	}

	void matchesStandOut() {
		Scene s("printf 'one\\nhit here\\nhit\\n'; sleep 5");
		s.terminal.setCurrentMatchColor("#ff00ff");
		QTRY_VERIFY(s.terminal.screenText().contains("here"));
		s.terminal.search("hit", false, false, false);
		QCOMPARE(s.terminal.searchMatchCount(), 2);
		const auto image = s.image();
		QCOMPARE(qAlpha(image.pixel(90, 0)), 0);
		QCOMPARE(QColor(image.pixel(1, Line + 1)), QColor("#ff00ff")); // the older match
		QCOMPARE(QColor(image.pixel(1, 2 * Line + 1)), QColor("#ff00ff")); // the current one
		const int line = qAlpha(image.pixel(90, Line)); // its whole line is fainter
		QVERIFY(line > 0);
		QVERIFY(line < 200);
		QCOMPARE(qAlpha(image.pixel(90, 2 * Line)), 255);
		s.terminal.endSearch();
		QCOMPARE(qAlpha(s.image().pixel(90, Line)), 0);
	}

	void matchesStayOnTheirLinesWhenOldHistoryIsDropped() {
		Scene s("seq 1 300; printf 'hit\\n'; read x; seq 1 3000; printf 'hit END'; sleep 5");
		s.terminal.setScrollbackLines(200);
		QTRY_VERIFY(s.terminal.screenText().contains("hit"));
		s.terminal.search("hit", false, false, false);
		QCOMPARE(s.terminal.searchMatchCount(), 1);
		QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, "\r");
		QCoreApplication::sendEvent(&s.terminal, &enter);
		QTRY_VERIFY(s.terminal.screenText().contains("END"));
		QTRY_COMPARE(s.terminal.searchMatchCount(), 1);
		QTest::qWait(300);
		const int total = s.terminal.scrollbackCount() + s.terminal.rows();
		const auto matches = s.terminal.overviewMatches(0, total);
		QCOMPARE(matches.size(), 1U);
		QCOMPARE(matches[0].row, total - 1);
	}

	// However much a program prints, the rows are not read all the time.
	void readsSeldomWhileAProgramPrints() {
		Scene s("while :; do echo some text that goes on and on; done");
		QTRY_VERIFY(s.terminal.scrollbackCount() > 1000);
		int pictures = 0;
		qint64 key = 0;
		QElapsedTimer clock;
		clock.start();
		while (clock.elapsed() < 1000) {
			QTest::qWait(5);
			s.window.grabWindow();
			if (s.minimap.image().cacheKey() != key) pictures++;
			key = s.minimap.image().cacheKey();
		}
		QVERIFY(pictures >= 2);
		QVERIFY2(pictures <= 11, qPrintable(QString::number(pictures)));
	}

	void reservedRoomNarrowsTheText() {
		Scene s("sleep 5");
		const int before = s.terminal.columns();
		QSignalSpy changed(&s.terminal, &TerminalItem::gridChanged);
		s.terminal.setReservedRight(110);
		QCOMPARE(s.terminal.columns(), static_cast<int>((640 - 110) / s.terminal.cellWidth()));
		QCOMPARE(changed.count(), 1);
		s.terminal.setReservedRight(0);
		QCOMPARE(s.terminal.columns(), before);
	}

	void survivesItsTerminal() {
		TerminalMinimap minimap;
		{
			TestItem terminal;
			minimap.setTerminal(&terminal);
		}
		QCOMPARE(minimap.terminal(), nullptr);
		QCOMPARE(minimap.offsetAt(10), 0);
	}
};

QTEST_MAIN(TstMinimap)
#include "tst_minimap.moc"
