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
		notifier.show(3, "Done", "a < b && c");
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
		notifier.show(1, "first", "");
		QTRY_COMPARE(this->mServer.shown.size(), 1);
		QTest::qWait(100);
		notifier.show(1, "second", "");
		notifier.show(2, "other", "");
		QTRY_COMPARE(this->mServer.shown.size(), 3);
		QCOMPARE(this->mServer.shown[1], QString("7|second|"));
		QCOMPARE(this->mServer.shown[2], QString("0|other|"));

		QTest::qWait(100);
		notifier.close(1);
		notifier.close(1);
		QTRY_COMPARE(this->mServer.closed, QList<uint> {7});
	}

	// Looked at before the server answered.
	void closedRightAway() {
		Notifier notifier;
		notifier.show(1, "first", "");
		notifier.close(1);
		QTRY_COMPARE(this->mServer.closed, QList<uint> {7});
	}

	void goesWithTheApp() {
		{
			Notifier notifier;
			notifier.show(1, "first", "");
			QTRY_COMPARE(this->mServer.shown.size(), 1);
			QTest::qWait(100);
		}
		QTRY_COMPARE(this->mServer.closed, QList<uint> {7});
	}
};

QTEST_GUILESS_MAIN(TstNotifier)
#include "tst_notifier.moc"
