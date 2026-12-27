#include <QDBusConnection>
#include <QDBusMessage>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

#include "systemtheme.hpp"

// Stands in for the desktop portal, on a bus of its own.
class FakePortal: public QObject {
	Q_OBJECT
	Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Settings")

public slots:
	QDBusVariant Read(const QString& group, const QString& key) {
		if (group != "org.freedesktop.appearance" || key != "color-scheme") return {};
		return QDBusVariant(QVariant::fromValue(QDBusVariant(this->scheme)));
	}

public:
	uint scheme = 0;
};

class TstSystemTheme: public QObject {
	Q_OBJECT

private slots:
	void onlyDarkIsDark() {
		QVERIFY(SystemTheme::isLight(0U)); // no preference
		QVERIFY(!SystemTheme::isLight(1U));
		QVERIFY(SystemTheme::isLight(2U));
		QVERIFY(!SystemTheme::isLight(QVariant::fromValue(QDBusVariant(QVariant::fromValue(QDBusVariant(1U))))));
		QVERIFY(SystemTheme::isLight(QVariant::fromValue(QDBusVariant(QVariant::fromValue(QDBusVariant(2U))))));
		QVERIFY(!SystemTheme::isLight({})); // no answer
	}

	void followsThePortal() {
		const auto program = QStandardPaths::findExecutable("dbus-daemon");
		if (program.isEmpty()) QSKIP("no dbus-daemon");
		QProcess daemon;
		daemon.start(program, {"--session", "--nofork", "--print-address"});
		QVERIFY(daemon.waitForReadyRead(5000));
		const auto address = daemon.readLine().trimmed();
		qputenv("DBUS_SESSION_BUS_ADDRESS", address); // before anything uses the session bus

		auto bus = QDBusConnection::connectToBus(QString::fromUtf8(address), "portal");
		FakePortal portal;
		portal.scheme = 2;
		QVERIFY(bus.registerObject("/org/freedesktop/portal/desktop", &portal, QDBusConnection::ExportAllSlots));
		QVERIFY(bus.registerService("org.freedesktop.portal.Desktop"));

		SystemTheme theme;
		QVERIFY(!theme.light()); // until the portal has answered
		QSignalSpy spy(&theme, &SystemTheme::lightChanged);
		QTRY_VERIFY(theme.light());

		const auto change = [&bus](const QString& key, uint value) {
			auto signal = QDBusMessage::createSignal("/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", "SettingChanged");
			signal << "org.freedesktop.appearance" << key << QVariant::fromValue(QDBusVariant(value));
			return bus.send(signal);
		};
		QVERIFY(change("contrast", 1));
		QVERIFY(change("color-scheme", 1));
		QTRY_VERIFY(!theme.light());
		QCOMPARE(spy.count(), 2);

		QDBusConnection::disconnectFromBus("portal");
		daemon.kill();
		daemon.waitForFinished();
	}
};

QTEST_GUILESS_MAIN(TstSystemTheme)
#include "tst_systemtheme.moc"
