#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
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

	void quotesOnlyWhatNeedsIt() {
		QCOMPARE(quoteForShell("/home/me/Größe_1.txt"), QString("/home/me/Größe_1.txt"));
		QCOMPARE(quoteForShell("/tmp/a b"), QString("'/tmp/a b'"));
		QCOMPARE(quoteForShell(""), QString("''"));
	}

	// Every shell has to read the word back as it was.
	void quotedWordsSurviveShells_data() {
		QTest::addColumn<QString>("shell");
		for (const char* s: {"sh", "bash", "zsh", "fish"}) QTest::newRow(s) << QString(s);
	}
	void quotedWordsSurviveShells() {
		QFETCH(QString, shell);
		const auto path = QStandardPaths::findExecutable(shell);
		if (path.isEmpty()) QSKIP("not installed");
		// Without the user's own files, which may do anything.
		const QTemporaryDir home;
		auto environment = QProcessEnvironment::systemEnvironment();
		environment.insert("HOME", home.path());
		environment.remove("XDG_CONFIG_HOME");
		environment.remove("ZDOTDIR");
		for (const QString word: {"a b", "it's", "'", "back\\slash", "end\\", "\\'", "$HOME `id` $(id)", "*?[x]{a,b}", "#x ~ ! & ; | < >", "two\nlines", "100%", "\"q\"", "-x"}) {
			QProcess process;
			process.setProcessEnvironment(environment);
			process.setStandardInputFile(QProcess::nullDevice());
			process.start(path, {"-c", "printf '<%s>' " + quoteForShell(word)});
			QVERIFY(process.waitForFinished(5000));
			QCOMPARE(QString::fromUtf8(process.readAllStandardOutput()), "<" + word + ">");
		}
	}

	void refusesUnclosedQuotes() {
		QVERIFY(!splitCommandLine("sh -c 'sleep 3").has_value());
		QVERIFY(!splitCommandLine("echo \"x").has_value());
	}
};

QTEST_GUILESS_MAIN(TstCommandLine)
#include "tst_commandline.moc"
