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

	static QRgb imageGray(const Scene& s, qreal strength) {
		const auto part = [strength](int a, int b) { return a + (b - a) * strength; };
		const QColor bg = s.terminal.background();
		const QColor fg = s.terminal.foreground();
		return qRgb(qRound(part(bg.red(), fg.red())), qRound(part(bg.green(), fg.green())), qRound(part(bg.blue(), fg.blue())));
	}
	static bool similar(QRgb a, QRgb b) {
		return std::abs(qAlpha(a) - qAlpha(b)) < 3 && std::abs(qRed(a) - qRed(b)) < 3 && std::abs(qGreen(a) - qGreen(b)) < 3 && std::abs(qBlue(a) - qBlue(b)) < 3;
	}

	void imagesAreBoxesWithAnX() {
		// 20 columns and 10 rows from the third column of the second line on, so 20 x 20 pixels.
		Scene s("printf 'a\\n  \\033_Ga=T,f=24,s=1,v=1,c=20,r=10,C=1,q=2;AAAA\\033\\\\\\n\\nb     X'; read x; printf '\\033_Ga=d,d=A,q=2\\033\\\\END'; sleep 5");
		QTRY_VERIFY(s.terminal.screenText().contains("X"));
		auto image = s.image();
		const QRgb gray = imageGray(s, 0.6);
		QCOMPARE(image.pixel(2, 0), 0U);
		QCOMPARE(image.pixel(1, Line), 0U);
		for (const int i: {0, 7, 19}) { // the frame
			QVERIFY(similar(image.pixel(2 + i, Line), gray));
			QVERIFY(similar(image.pixel(2 + i, Line + 19), gray));
			QVERIFY(similar(image.pixel(2, Line + i), gray));
			QVERIFY(similar(image.pixel(21, Line + i), gray));
		}
		QCOMPARE(image.pixel(22, Line), 0U);
		QCOMPARE(image.pixel(2, 11 * Line), 0U);
		QVERIFY(qAlpha(image.pixel(2 + 14, Line + 14)) > 100); // the X
		QVERIFY(qAlpha(image.pixel(2 + 14, Line + 5)) > 100);
		QCOMPARE(image.pixel(2 + 10, Line + 3), 0U); // between its lines
		QCOMPARE(image.pixel(2 + 15, Line + 10), 0U);
		QCOMPARE(image.pixel(6, 3 * Line), s.terminal.foreground().rgb()); // the text on it
		QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, "\r");
		QCoreApplication::sendEvent(&s.terminal, &enter);
		QTRY_VERIFY(s.terminal.screenText().contains("END"));
		QCOMPARE(s.image().pixel(2, Line), 0U); // deleted
	}

	// A narrower window cuts images off, it does not make them smaller.
	void cutOffImagesKeepTheirSize() {
		Scene s("printf '\\033_Ga=T,f=24,s=1,v=1,c=60,r=30,C=1,q=2;AAAA\\033\\\\x'; sleep 5");
		QTRY_VERIFY(s.terminal.screenText().contains("x"));
		const auto whole = s.image();
		QVERIFY(s.terminal.columns() > 60);
		QVERIFY(similar(whole.pixel(59, 15), imageGray(s, 0.6)));
		s.terminal.setWidth(s.terminal.cellWidth() * 45 + 1);
		QCOMPARE(s.terminal.columns(), 45);
		const auto cut = s.image();
		for (int y = 0; y < 30 * Line; y++) {
			for (int x = 0; x < 45; x++) QVERIFY(similar(cut.pixel(x, y), whole.pixel(x, y)));
		}
		QCOMPARE(cut.pixel(45, 0), 0U);
		QCOMPARE(cut.pixel(59, 15), 0U);
		s.terminal.setWidth(640);
		QCOMPARE(s.image(), whole);
	}

	void lowImagesAreFilled() {
		Scene s("printf '\\033_Ga=T,f=24,s=1,v=1,c=10,r=3,q=2;AAAA\\033\\\\\\nx'; sleep 5");
		QTRY_VERIFY(s.terminal.screenText().contains("x"));
		const auto image = s.image();
		for (const int x: {0, 4, 9}) {
			for (int y = 0; y < 3 * Line; y++) QVERIFY(similar(image.pixel(x, y), imageGray(s, 0.35)));
		}
		QCOMPARE(image.pixel(10, 0), 0U);
	}

	void placeholderCellsAreGray() {
		Scene s("printf 'a\\364\\216\\273\\256\\364\\216\\273\\256 x'; sleep 5"); // U+10EEEE twice
		QTRY_VERIFY(s.terminal.screenText().contains("x"));
		const auto image = s.image();
		QVERIFY(similar(image.pixel(1, 0), imageGray(s, 0.35)));
		QVERIFY(similar(image.pixel(2, 1), imageGray(s, 0.35)));
		QCOMPARE(image.pixel(3, 0), 0U);
	}

	// In the history, in another width, and gone with the lines that are dropped.
	void imagesStayOnTheirLines() {
		Scene s("seq 1 50; printf 'above\\n\\033_Ga=T,f=24,s=1,v=1,c=10,r=4,q=2;AAAA\\033\\\\\\nbelow\\n'; seq 1 60; printf END; read x; seq 1 3000; printf LAST; sleep 5");
		s.terminal.setScrollbackLines(200);
		QTRY_VERIFY(s.terminal.screenText().contains("END"));
		const QRgb gray = imageGray(s, 0.6);
		const auto grayRows = [&](const QImage& image) {
			QList<int> rows;
			for (int row = 0; row < image.height() / Line; row++) {
				if (similar(image.pixel(9, row * Line), gray) && similar(image.pixel(9, row * Line + 1), gray)) rows << row;
			}
			return rows;
		};
		const QList<int> expected {51, 52, 53, 54};
		QCOMPARE(grayRows(s.image()), expected);
		s.terminal.setWidth(400);
		QCOMPARE(grayRows(s.image()), expected);
		s.terminal.setWidth(640);
		QCOMPARE(grayRows(s.image()), expected);
		QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, "\r");
		QCoreApplication::sendEvent(&s.terminal, &enter);
		QTRY_VERIFY(s.terminal.screenText().contains("LAST"));
		s.terminal.setScrollOffset(s.terminal.scrollbackCount());
		QCOMPARE(grayRows(s.image()), QList<int>());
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
		Scene s("i=0; while [ $i -lt 900 ]; do printf '%*s\\n' $((i % 50 + 1)) x; i=$((i+1)); [ $((i % 100)) = 0 ] && printf '\\033_Ga=T,f=24,s=1,v=1,c=10,r=4,q=2;AAAA\\033\\\\'; done; printf END; sleep 5");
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
