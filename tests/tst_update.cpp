#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

// A package update replaces the interface's files while windows are open.
class TstUpdate: public QObject {
	Q_OBJECT

	static bool copyTree(const QString& from, const QString& to) {
		if (!QDir().mkpath(to)) return false;
		QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
		while (it.hasNext()) {
			const QString file = it.next();
			const QString target = to + '/' + QDir(from).relativeFilePath(file);
			if (!QDir().mkpath(QFileInfo(target).path()) || !QFile::copy(file, target)) return false;
		}
		return true;
	}

	// Like pacman: the new file is written next to the old one and renamed over it.
	static bool replace(const QString& path) {
		QFile old(path);
		if (!old.open(QIODevice::ReadOnly)) return false;
		QFile next(path + ".new");
		if (!next.open(QIODevice::WriteOnly)) return false;
		next.write(old.readAll() + "\n// new version\n");
		next.close();
		return ::rename(qPrintable(next.fileName()), qPrintable(path)) == 0;
	}

	// How often the program in the tab was started, after the files were replaced.
	static int startsAfterUpdate(bool hotReload, int waitMs) {
		QTemporaryDir dir;
		const QString shell = dir.filePath("quickshell");
		const QString starts = dir.filePath("starts");
		if (!copyTree(DUX_CONSOLE_TEST_SHELL, shell)) return -1;
		for (const char* sub: {"config", "state", "cache", "runtime"}) QDir(dir.path()).mkdir(sub);
		QFile::setPermissions(dir.filePath("runtime"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

		auto env = QProcessEnvironment::systemEnvironment();
		env.insert("QT_QPA_PLATFORM", "offscreen");
		env.insert("QT_QUICK_BACKEND", "software");
		env.insert("XDG_CONFIG_HOME", dir.filePath("config"));
		env.insert("XDG_STATE_HOME", dir.filePath("state"));
		env.insert("XDG_CACHE_HOME", dir.filePath("cache"));
		env.insert("XDG_RUNTIME_DIR", dir.filePath("runtime"));
		env.insert("DUX_CONSOLE_SHELL", shell);
		env.remove("DUX_CONSOLE_ENABLE_HOTRELOAD");
		if (hotReload) env.insert("DUX_CONSOLE_ENABLE_HOTRELOAD", "1");

		const auto count = [&starts] {
			QFile f(starts);
			return f.open(QIODevice::ReadOnly) ? static_cast<int>(f.readAll().count('\n')) : 0;
		};
		QProcess app;
		app.setProcessEnvironment(env);
		app.setProcessChannelMode(QProcess::ForwardedChannels);
		app.start(DUX_CONSOLE_TEST_BINARY, {"-e", "sh", "-c", "echo started >> '" + starts + "'; exec sleep 60"});
		int result = -1;
		if (QTest::qWaitFor([&] { return count() == 1; }, 15000)) {
			QTest::qWait(500); // the watcher is set up after the window
			if (replace(shell + "/Modules/MainWindow.qml") && replace(shell + "/shell.qml")) {
				(void) QTest::qWaitFor([&] { return count() > 1; }, waitMs);
				result = app.state() == QProcess::Running ? count() : -2;
			}
		}
		app.terminate();
		if (!app.waitForFinished(5000)) { app.kill(); app.waitForFinished(); }
		return result;
	}

private slots:
	void programsSurviveAnUpdate() { QCOMPARE(startsAfterUpdate(false, 3000), 1); }

	// Also proves that the test above would notice a reload.
	void developersCanTurnHotReloadOn() { QCOMPARE(startsAfterUpdate(true, 15000), 2); }
};

QTEST_GUILESS_MAIN(TstUpdate)
#include "tst_update.moc"
