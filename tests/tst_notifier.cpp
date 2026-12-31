#include <QDBusConnection>
#include <QDBusMessage>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

#include "notifier.hpp"

// Stands in for the desktop's notification server, on a bus of its own.
class FakeServer: public QObject {
	Q_OBJECT
	Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
	QStringList shown; // "replaced id|summary|body"
	QList<uint> closed;
	uint nextId = 7;

public slots:
	uint Notify(const QString&, uint replaces, const QString&, const QString& summary, const QString& body, const QStringList&, const QVariantMap&, int) {
		this->shown << QStringLiteral("%1|%2|%3").arg(replaces).arg(summary, body);
		return replaces ? replaces : this->nextId++;
	}
	void CloseNotification(uint id) { this->closed << id; }
};

class TstNotifier: public QObject {
	Q_OBJECT

	QProcess mDaemon;
	FakeServer mServer;

	static void send(const char* name, uint id, const QVariant& argument) {
		auto signal = QDBusMessage::createSignal("/org/freedesktop/Notifications", "org.freedesktop.Notifications", name);
		signal << id << argument;
		QVERIFY(QDBusConnection("server").send(signal));
	}

private slots:
	void initTestCase() {
		const auto program = QStandardPaths::findExecutable("dbus-daemon");
		if (program.isEmpty()) QSKIP("no dbus-daemon");
		this->mDaemon.start(program, {"--session", "--nofork", "--print-address"});
		QVERIFY(this->mDaemon.waitForReadyRead(5000));
		const auto address = this->mDaemon.readLine().trimmed();
		qputenv("DBUS_SESSION_BUS_ADDRESS", address); // before anything uses the session bus
		auto bus = QDBusConnection::connectToBus(QString::fromUtf8(address), "server");
		QVERIFY(bus.isConnected());
		QVERIFY(bus.registerObject("/org/freedesktop/Notifications", &this->mServer, QDBusConnection::ExportAllSlots));
		QVERIFY(bus.registerService("org.freedesktop.Notifications"));
	}

	void cleanupTestCase() {
		if (this->mDaemon.state() == QProcess::NotRunning) return;
		this->mDaemon.kill();
		this->mDaemon.waitForFinished();
	}

	void init() {
		QTest::qWait(50); // what the last test still sends
		this->mServer.shown.clear();
		this->mServer.closed.clear();
		this->mServer.nextId = 7;
	}

	void aClickNamesTheTab() {
		Notifier notifier;
		QSignalSpy activated(&notifier, &Notifier::activated);
		notifier.showCommand(3, "Done", "a < b && c");
		QTRY_COMPARE(this->mServer.shown, QStringList {"0|Done|a &lt; b &amp;&amp; c"});
		QTest::qWait(100); // the answer with the id

		send("ActionInvoked", 99, "default"); // another program's
		send("ActivationToken", 7, "token");
		send("ActionInvoked", 7, "default");
		QTRY_COMPARE(activated.count(), 1);
		QCOMPARE(activated[0][0].toInt(), 3);
		QCOMPARE(activated[0][1].toString(), QString("token"));
	}

	void oneNotificationPerTab() {
		Notifier notifier;
		notifier.showCommand(1, "first", "");
		QTRY_COMPARE(this->mServer.shown.size(), 1);
		QTest::qWait(100);
		notifier.showCommand(1, "second", "");
		notifier.showCommand(2, "other", "");
		QTRY_COMPARE(this->mServer.shown.size(), 3);
		QCOMPARE(this->mServer.shown[1], QString("7|second|"));
		QCOMPARE(this->mServer.shown[2], QString("0|other|"));

		QTest::qWait(100);
		notifier.close(1);
		notifier.close(1);
		QTRY_COMPARE(this->mServer.closed, QList<uint> {7});
	}

	void aStatusTakesThePlaceOfItsDouble() {
		Notifier notifier;
		notifier.showProgram(1, "agent", "needs you");
		notifier.showProgram(2, "other tab", "");
		QTRY_COMPARE(this->mServer.shown.size(), 2);
		QTest::qWait(100);
		notifier.showStatus(1, "Waiting", "Apply\u202e?");
		QTRY_COMPARE(this->mServer.closed, QList<uint> {7});
		QTRY_COMPARE(this->mServer.shown.size(), 3);
		QCOMPARE(this->mServer.shown[2], QString("0|Waiting|Apply?"));
		QTest::qWait(100);
		notifier.closeStatus(1);
		QTRY_COMPARE(this->mServer.closed, (QList<uint> {7, 9}));
	}

	void passwordNotificationsGoAlone() {
		Notifier notifier;
		notifier.showCommand(1, "command", "");
		notifier.showPassword(1, "password", "");
		notifier.showPassword(2, "other tab", "");
		QTRY_COMPARE(this->mServer.shown, (QStringList {"0|command|", "0|password|", "0|other tab|"}));
		QTest::qWait(100);
		notifier.closePassword(1);
		QTRY_COMPARE(this->mServer.closed, QList<uint> {8});
	}

	void programsGetOnePerSecond() {
		Notifier notifier;
		notifier.showCommand(1, "command", "");
		for (int i = 1; i <= 50; i++) notifier.showProgram(1, "step", QString::number(i));
		notifier.showProgram(2, "other tab", "");
		QTRY_COMPARE(this->mServer.shown, (QStringList {"0|command|", "0|step|1", "0|other tab|"}));
		QTRY_COMPARE(this->mServer.shown.size(), 4); // nothing is replaced, and the newest one comes
		QCOMPARE(this->mServer.shown[3], QString("0|step|50"));

		notifier.showProgram(1, "too fast", "");
		notifier.close(1); // all of the tab, and the one that waits never comes
		QTRY_COMPARE(this->mServer.closed.size(), 3);
		QTest::qWait(1200);
		QCOMPARE(this->mServer.shown.size(), 4);

		// The same text again, while it is still shown, takes its place.
		notifier.showProgram(1, "a\x1b\x07 b", "");
		QTRY_COMPARE(this->mServer.shown.size(), 5);
		QCOMPARE(this->mServer.shown[4], QString("0|a b|"));
		notifier.showProgram(1, "a b", "");
		QTRY_COMPARE(this->mServer.shown.size(), 6);
		QVERIFY(!this->mServer.shown[5].startsWith("0|"));
	}

	// Replaced twice before the server answered: the one that stays is not closed.
	void quickReplacementsStay() {
		Notifier notifier;
		notifier.showCommand(1, "first", "");
		QTRY_COMPARE(this->mServer.shown.size(), 1);
		QTest::qWait(100);
		notifier.showCommand(1, "second", "");
		notifier.showCommand(1, "third", "");
		QTRY_COMPARE(this->mServer.shown.size(), 3);
		QTest::qWait(100);
		QVERIFY(this->mServer.closed.isEmpty());
	}

	// Looked at before the server answered.
	void closedRightAway() {
		Notifier notifier;
		notifier.showCommand(1, "first", "");
		notifier.close(1);
		QTRY_COMPARE(this->mServer.closed, QList<uint> {7});
	}

	void goesWithTheApp() {
		{
			Notifier notifier;
			notifier.showCommand(1, "first", "");
			QTRY_COMPARE(this->mServer.shown.size(), 1);
			QTest::qWait(100);
		}
		QTRY_COMPARE(this->mServer.closed, QList<uint> {7});
	}
};

QTEST_GUILESS_MAIN(TstNotifier)
#include "tst_notifier.moc"
