#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "places.hpp"

class TstPlaces: public QObject {
	Q_OBJECT

private slots:
	void readsUserDirs() {
		const QString config = "# comment\n"
		                       "XDG_DOWNLOAD_DIR=\"$HOME/Téléchargements\"\n"
		                       "XDG_PROJECTS_DIR=\"$HOME/Old\"\n"
		                       "XDG_PROJECTS_DIR=\"$HOME/My \\\"Projekte\\\"\"\n"
		                       "XDG_MUSIC_DIR=\"/data/Musik/\"\n"
		                       "XDG_DESKTOP_DIR=\"$HOME/\"\n"
		                       "XDG_VIDEOS_DIR=\"relative\"\n";
		QCOMPARE(places::userDir(config, u"DOWNLOAD", "/home/a"), QString("/home/a/Téléchargements"));
		QCOMPARE(places::userDir(config, u"PROJECTS", "/home/a"), QString("/home/a/My \"Projekte\""));
		QCOMPARE(places::userDir(config, u"MUSIC", "/home/a"), QString("/data/Musik"));
		QCOMPARE(places::userDir(config, u"DESKTOP", "/home/a"), QString("/home/a"));
		QCOMPARE(places::userDir(config, u"VIDEOS", "/home/a"), QString());
		QCOMPARE(places::userDir(config, u"PICTURES", "/home/a"), QString());
	}

	void tellsPlacesApart_data() {
		QTest::addColumn<QString>("path");
		QTest::addColumn<QString>("kind");
		const auto row = [](const char* path, const char* kind) { QTest::newRow(path) << QString(path) << QString(kind); };
		row("/nohome/a", "home");
		row("/nohome/a/x", "");
		row("/nohome/ab", "");
		row("/nohome/a/Scaricati", "downloads");
		row("/nohome/a/Scaricati/x/y", "downloads");
		row("/nohome/a/Scaricati2", "");
		row("/nohome/a/Documenti", "documents");
		row("/nohome/a/Documenti/Progetti/x", "projects"); // the innermost
		row("/mnt/data/Musica", "music");
		row("/mnt/data", "drive");
		row("/run/media/a/stick", "drive");
		row("/run/user", "system");
		row("/", "system");
		row("/etc", "system");
		row("/usr/share", "system");
		row("/etcetera", "");
		row("/tmp", "");
		row("", "");
	}

	void tellsPlacesApart() {
		QFETCH(QString, path);
		QFETCH(QString, kind);
		const places::Places p {"/nohome/a", {{"downloads", "/nohome/a/Scaricati"}, {"projects", "/nohome/a/Documenti/Progetti"},
		    {"documents", "/nohome/a/Documenti"}, {"music", "/mnt/data/Musica"}}};
		QCOMPARE(places::kindOf(path, p), kind);
	}

	void homesInSystemFolders() {
		const places::Places p {"/var/home/a", {}};
		QCOMPARE(places::kindOf("/var/home/a", p), QString("home"));
		QCOMPARE(places::kindOf("/var/home/a/x", p), QString());
		QCOMPARE(places::kindOf("/var/log", p), QString("system"));
	}

	void findsRepositories() {
		QTemporaryDir dir;
		const auto home = QFileInfo(dir.path()).canonicalFilePath();
		const places::Places p {home, {{"projects", home + "/Projects"}}};
		QVERIFY(QDir(home).mkpath("Projects/one/.git") && QDir(home).mkpath("Projects/one/src/deep"));
		QVERIFY(QDir(home).mkpath("Projects/tree") && QDir(home).mkpath("other"));
		QFile worktree(home + "/Projects/tree/.git");
		QVERIFY(worktree.open(QFile::WriteOnly));
		QCOMPARE(places::kindOf(home + "/Projects", p), QString("projects"));
		QCOMPARE(places::kindOf(home + "/Projects/one", p), QString("repository"));
		QCOMPARE(places::kindOf(home + "/Projects/one/src/deep", p), QString("repository"));
		QCOMPARE(places::kindOf(home + "/Projects/tree", p), QString("repository"));
		// Dotfiles kept in the home folder do not make everything a project.
		QVERIFY(QDir(home).mkpath(".git"));
		QCOMPARE(places::kindOf(home, p), QString("home"));
		QCOMPARE(places::kindOf(home + "/other", p), QString());
		QCOMPARE(places::kindOf(home + "/Projects", p), QString("projects"));
	}
};

QTEST_GUILESS_MAIN(TstPlaces)
#include "tst_places.moc"
