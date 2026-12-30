#include <QSysInfo>
#include <QTemporaryDir>
#include <QTest>

#include "links.hpp"
#include "localfile.hpp"

class TstLinks: public QObject {
	Q_OBJECT

	// The URLs found in `text`, as strings.
	static QStringList urls(const QString& text) {
		QStringList out;
		for (const auto& span: links::findUrls(text)) out << text.mid(span.start, span.length);
		return out;
	}

private slots:
	void findsUrlsOfEveryScheme() {
		QCOMPARE(urls("see https://example.org/a?b=c#d now"), QStringList {"https://example.org/a?b=c#d"});
		QCOMPARE(urls("http://x.y ftp://files.example.org/pub file:///etc/hosts mailto:me@example.org"),
		    (QStringList {"http://x.y", "ftp://files.example.org/pub", "file:///etc/hosts", "mailto:me@example.org"}));
		QCOMPARE(urls("HTTPS://EXAMPLE.ORG"), QStringList {"HTTPS://EXAMPLE.ORG"});
	}

	void findsSeveralInOneLine() {
		const QString text = "a https://one.example b https://two.example/x c";
		const auto spans = links::findUrls(text);
		QCOMPARE(spans.size(), 2);
		QCOMPARE(spans[0], (links::Span {2, 19}));
		QCOMPARE(text.mid(spans[1].start, spans[1].length), QString("https://two.example/x"));
	}

	void leavesOutSentencePunctuation() {
		QCOMPARE(urls("Go to https://example.org."), QStringList {"https://example.org"});
		QCOMPARE(urls("https://example.org/a, https://example.org/b; done"), (QStringList {"https://example.org/a", "https://example.org/b"}));
		QCOMPARE(urls("really https://example.org/?!"), QStringList {"https://example.org/"});
		QCOMPARE(urls("https://example.org/path:"), QStringList {"https://example.org/path"});
	}

	void keepsBracketsTheUrlOpens() {
		QCOMPARE(urls("(see https://example.org/x)"), QStringList {"https://example.org/x"});
		QCOMPARE(urls("https://en.wikipedia.org/wiki/Foo_(bar)"), QStringList {"https://en.wikipedia.org/wiki/Foo_(bar)"});
		QCOMPARE(urls("(https://en.wikipedia.org/wiki/Foo_(bar))."), QStringList {"https://en.wikipedia.org/wiki/Foo_(bar)"});
		QCOMPARE(urls("[link](https://example.org/a)"), QStringList {"https://example.org/a"});
	}

	void stopsAtQuotesAnglesAndBoxLines() {
		QCOMPARE(urls("url='https://example.org/a' x"), QStringList {"https://example.org/a"});
		QCOMPARE(urls("\"https://example.org/b\""), QStringList {"https://example.org/b"});
		QCOMPARE(urls("<https://example.org/c>"), QStringList {"https://example.org/c"});
		QCOMPARE(urls(QStringLiteral("│https://example.org/d│")), QStringList {"https://example.org/d"});
	}

	void needsSomethingAfterTheScheme() {
		QCOMPARE(urls("https:// mailto: http://."), QStringList {});
		QCOMPARE(urls("xhttps://example.org"), QStringList {});
		QCOMPARE(urls("git+https://example.org"), QStringList {});
	}

	void findsFiles_data() {
		QTest::addColumn<QString>("text");
		QTest::addColumn<QStringList>("found"); // as written in the text
		QTest::newRow("compiler") << "src/foo.cpp:42:7: error: no" << QStringList {"src/foo.cpp"};
		QTest::newRow("only a line") << "at src/foo.cpp:42" << QStringList {"src/foo.cpp"};
		QTest::newRow("in brackets") << "src/foo.cpp(42): x (see README.md)." << QStringList {"src/foo.cpp", "README.md"};
		QTest::newRow("grep") << "src/foo.cpp:int main() src/foo.cpp:3:int" << QStringList {"src/foo.cpp", "src/foo.cpp"};
		QTest::newRow("sentence") << "Read README.md, then ~/x.sh." << QStringList {"README.md", "~/x.sh"};
		QTest::newRow("option") << "--file=README.md" << QStringList {"README.md"};
		QTest::newRow("quoted") << "'a b.md' \"a b.md\" `README.md`" << QStringList {"a b.md", "a b.md", "README.md"};
		QTest::newRow("quoted sentence") << "'see README.md'" << QStringList {"README.md"};
		QTest::newRow("icon") << QStringLiteral("\uf15bREADME.md") << QStringList {"README.md"};
		QTest::newRow("colon in the name") << "odd:1" << QStringList {"odd:1"};
		QTest::newRow("unknown") << "nothing here/or/there . .. / //" << QStringList {};
		QTest::newRow("inside a URL") << "https://README.md ssh://README.md" << QStringList {"https://README.md"};
	}
	void findsFiles() {
		QFETCH(QString, text);
		QFETCH(QStringList, found);
		const QStringList files = {"src/foo.cpp", "README.md", "~/x.sh", "a b.md", "odd:1", ".", "..", "/", "//"};
		QStringList out;
		for (const auto& [span, target]: links::findLinks(text, [&files](const QString& name) { return files.contains(name) ? "/r/" + name : QString(); })) {
			out << text.mid(span.start, span.length);
			QVERIFY(target == out.last() || target == "/r/" + out.last());
		}
		QCOMPARE(out, found);
	}

	void knowsPrograms() {
		QTemporaryDir dir;
		auto file = [&dir](const char* name, const QByteArray& content) {
			QFile f(dir.filePath(name));
			[&f] { QVERIFY(f.open(QIODevice::WriteOnly)); }();
			f.write(content);
			f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
			return f.fileName();
		};
		QVERIFY(localfile::isProgram(QFileInfo("/proc/self/exe").symLinkTarget()));
		QVERIFY(localfile::isProgram(file("unknown", QByteArray("\0\1\2\3", 4))));
		QVERIFY(localfile::isProgram(file("setup.exe", "MZ")));
		QVERIFY(localfile::isProgram(file("app.jar", "PK")));
		QVERIFY(!localfile::isProgram(file("run.sh", "#!/bin/sh\n")));
		QVERIFY(!localfile::isProgram(file("photo.png", "\x89PNG\r\n\x1a\n"))); // executable on a drive without permissions
		QVERIFY(!localfile::isProgram(dir.path()));
	}

	void opensOnlyAllowedSchemes() {
		QCOMPARE(links::openableUrl("https://example.org/a"), QUrl("https://example.org/a"));
		QVERIFY(links::openableUrl("http://example.org").isValid());
		QVERIFY(links::openableUrl("ftp://example.org/pub").isValid());
		QVERIFY(links::openableUrl("mailto:me@example.org").isValid());
		QVERIFY(!links::openableUrl("ssh://example.org").isValid());
		QVERIFY(!links::openableUrl("javascript:alert(1)").isValid());
		QVERIFY(!links::openableUrl("myapp://do-something").isValid());
		QVERIFY(!links::openableUrl("https://").isValid());
		QVERIFY(!links::openableUrl("mailto:").isValid());
		QVERIFY(!links::openableUrl("").isValid());
	}

	void opensFilesOnlyOnThisMachine() {
		QCOMPARE(links::openableUrl("file:///etc/hosts"), QUrl("file:///etc/hosts"));
		QCOMPARE(links::openableUrl("file://localhost/etc/hosts"), QUrl("file:///etc/hosts"));
		const auto host = QSysInfo::machineHostName();
		if (!host.isEmpty()) QCOMPARE(links::openableUrl("file://" + host + "/etc/hosts"), QUrl("file:///etc/hosts"));
		QVERIFY(!links::openableUrl("file://some-other-machine.invalid/etc/hosts").isValid());
	}
};

QTEST_GUILESS_MAIN(TstLinks)
#include "tst_links.moc"
