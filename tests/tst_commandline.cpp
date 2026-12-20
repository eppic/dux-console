#include <QTest>

#include "commandline.hpp"

class TstCommandLine: public QObject {
	Q_OBJECT

	static QStringList split(const QString& command) {
		const auto words = splitCommandLine(command);
		return words.value_or(QStringList {"<unclosed>"});
	}

private slots:
	void splitsAtBlanks() {
		QCOMPARE(split("btop"), QStringList {"btop"});
		QCOMPARE(split("  htop   -d  10 "), (QStringList {"htop", "-d", "10"}));
		QCOMPARE(split("a\tb"), (QStringList {"a", "b"}));
		QCOMPARE(split(""), QStringList {});
		QCOMPARE(split("   "), QStringList {});
	}

	void singleQuotesKeepEverything() {
		QCOMPARE(split("sh -c 'sleep 3'"), (QStringList {"sh", "-c", "sleep 3"}));
		QCOMPARE(split(R"(echo 'a "b" \c $d')"), (QStringList {"echo", R"(a "b" \c $d)"}));
	}

	void doubleQuotesKeepAllButEscapes() {
		QCOMPARE(split(R"(sh -c "printf 'x y'")"), (QStringList {"sh", "-c", "printf 'x y'"}));
		QCOMPARE(split(R"(echo "a \"b\" \\ \$HOME \n")"), (QStringList {"echo", R"(a "b" \ $HOME \n)"}));
	}

	void backslashOutsideQuotes() {
		QCOMPARE(split(R"(ls my\ file)"), (QStringList {"ls", "my file"}));
		QCOMPARE(split(R"(echo \'x)"), (QStringList {"echo", "'x"}));
	}

	void joinsAdjacentPartsAndKeepsEmptyWords() {
		QCOMPARE(split(R"(a'b'"c"d)"), QStringList {"abcd"});
		QCOMPARE(split("prog '' \"\" x"), (QStringList {"prog", "", "", "x"}));
	}

	void expandsNothing() {
		QCOMPARE(split("echo $HOME ~ *"), (QStringList {"echo", "$HOME", "~", "*"}));
	}

	void refusesUnclosedQuotes() {
		QVERIFY(!splitCommandLine("sh -c 'sleep 3").has_value());
		QVERIFY(!splitCommandLine("echo \"x").has_value());
	}
};

QTEST_GUILESS_MAIN(TstCommandLine)
#include "tst_commandline.moc"
