#include <QTest>

#include "contrast.hpp"

class TstContrast: public QObject {
	Q_OBJECT

private slots:
	void measures() {
		QCOMPARE(qRound(contrast::ratio(Qt::black, Qt::white)), 21);
		QCOMPARE(contrast::ratio(QColor("#123456"), QColor("#123456")), 1.0);
	}

	void keepsReadableColors() {
		QCOMPARE(contrast::readable(QColor("#793921"), QColor("#f5f7f0"), 3), QColor("#793921"));
	}

	void reachesTheMinimumOnEveryBackground() {
		for (int bg = 0; bg < 256; bg += 5) {
			for (int fg = 0; fg < 256; fg += 5) {
				const QColor background(bg, bg, bg);
				QVERIFY(contrast::ratio(contrast::readable(QColor(fg, 255 - fg, fg), background, 3), background) >= 3);
				QVERIFY(contrast::ratio(contrast::readable(QColor(fg, fg, fg), background, 3), background) >= 3);
			}
		}
	}

	void changesNoMoreThanNeeded() {
		const QColor background("#f5f7f0");
		const auto gray = contrast::readable(QColor("#babfbb"), background, 3);
		QVERIFY(contrast::ratio(gray, background) < 3.2);
		const auto red = contrast::readable(QColor("#ff9090"), background, 3);
		QVERIFY(red.red() > red.green() + 40); // still red
	}

	void goesTheOtherWayWithoutRoom() {
		// A little lighter than a light background: only darker text can be read.
		QVERIFY(contrast::readable(Qt::white, QColor("#f5f7f0"), 3).lightness() < 160);
		QVERIFY(contrast::readable(Qt::black, QColor("#0b0f0b"), 3).lightness() > 80);
	}

	void knowsGraphics() {
		for (const char32_t c: {U'▀', U'─', U'\ue0b0', U'\U0001fb00'}) QVERIFY(contrast::isGraphic(QString::fromUcs4(&c, 1)));
		for (const auto& text: {"", " ", "a", "ä", "⠿", "😀"}) QVERIFY(!contrast::isGraphic(QString::fromUtf8(text)));
	}
};

QTEST_GUILESS_MAIN(TstContrast)
#include "tst_contrast.moc"
