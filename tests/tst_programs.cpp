#include <QTest>

#include "programs.hpp"

class TstPrograms: public QObject {
	Q_OBJECT

private slots:
	void namesProcesses_data() {
		QTest::addColumn<QString>("process");
		QTest::addColumn<QByteArray>("cmdline");
		QTest::addColumn<QStringList>("names");
		const auto row = [](const char* tag, const char* process, const char* args, const QStringList& names) {
			QTest::newRow(tag) << QString(process) << QByteArray(args).replace(' ', '\0').append('\0') << names;
		};
		row("plain", "nvim", "nvim a.txt", {"nvim"});
		row("path", "vim", "/usr/bin/vi x", {"vim", "vi"});
		row("node", "node-MainThread", "node --no-warnings /usr/bin/gemini -p", {"node-MainThread", "node", "gemini"});
		row("node script", "node", "/usr/bin/node /opt/x/copilot.js", {"node", "copilot"});
		row("python", "aider", "/usr/bin/python3.14 /usr/bin/aider", {"aider", "python3.14", "aider"});
		row("python module", "python3", "python3 -m aider", {"python3", "aider"});
		row("python code", "python3", "python3 -c claude", {"python3"});
		row("cursor", "node", "/home/a/.local/bin/agent --use-system-ca /home/a/.local/share/cursor-agent/versions/1/index.js",
		    {"node", "agent", "cursor-agent"});
		row("nix", ".htop-wrapped", "htop", {"htop"});
		row("an argument is no name", "cat", "cat /tmp/claude", {"cat"});
		QTest::newRow("nothing") << QString("x") << QByteArray() << QStringList {"x"};
	}

	void namesProcesses() {
		QFETCH(QString, process);
		QFETCH(QByteArray, cmdline);
		QFETCH(QStringList, names);
		QCOMPARE(programs::namesOf(process, cmdline), names);
	}

	void tellsKindsApart() {
		const auto kind = [](const QStringList& processes) {
			QList<QStringList> list;
			for (const auto& p: processes) list.append(QStringList {p});
			return programs::kindOf(list);
		};
		QCOMPARE(kind({}), QString());
		QCOMPARE(kind({"make", "cc1"}), QString());
		QCOMPARE(kind({"less"}), QString());
		QCOMPARE(kind({"btop"}), QString("monitor"));
		QCOMPARE(kind({"git", "nvim"}), QString("editor"));
		QCOMPARE(kind({"yazi", "nvim"}), QString("editor"));
		QCOMPARE(kind({"yazi"}), QString("files"));
		QCOMPARE(kind({"ssh"}), QString("remote"));
		QCOMPARE(kind({"git", "ssh"}), QString()); // git pull
		QCOMPARE(kind({"claude", "git", "vim"}), QString("chatbot"));
		QCOMPARE(programs::kindOf({{"node", "gemini"}}), QString("chatbot"));
	}
};

QTEST_GUILESS_MAIN(TstPrograms)
#include "tst_programs.moc"
