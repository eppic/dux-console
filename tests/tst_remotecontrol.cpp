#include <future>
#include <memory>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "remotecontrol.hpp"

// The server side runs in this thread's event loop; the blocking client runs beside it.
class TstRemoteControl: public QObject {
	Q_OBJECT

	QTemporaryDir mRuntime;

	static std::future<QByteArray> sendAsync(const QJsonObject& request, qint64 window = 0, QString* error = nullptr) {
		return std::async(std::launch::async, [request, window, error] {
			QString ignored;
			return RemoteControl::send(request, window, error ? error : &ignored, 3000);
		});
	}

	static QByteArray wait(std::future<QByteArray>& f) {
		for (int i = 0; i < 300 && f.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready; i++) QTest::qWait(10);
		return f.get();
	}

	static int listenAt(const QString& path) {
		const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
		sockaddr_un addr {};
		addr.sun_family = AF_UNIX;
		const auto bytes = path.toLocal8Bit();
		std::memcpy(addr.sun_path, bytes.constData(), static_cast<size_t>(bytes.size()));
		if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(fd, 4) != 0) {
			::close(fd);
			return -1;
		}
		return fd;
	}

	static void answerOnce(int listener, const char* answer) {
		const int c = ::accept(listener, nullptr, nullptr);
		if (c < 0) return;
		char buf[512];
		(void) ::read(c, buf, sizeof(buf));
		const QByteArray line = QByteArray(answer) + '\n';
		(void) ::write(c, line.constData(), static_cast<size_t>(line.size()));
		::close(c);
	}

	static QByteArray rawExchange(const QString& path, const QByteArray& data) {
		const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
		sockaddr_un addr {};
		addr.sun_family = AF_UNIX;
		const auto bytes = path.toLocal8Bit();
		std::memcpy(addr.sun_path, bytes.constData(), static_cast<size_t>(bytes.size()));
		if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
			::close(fd);
			return {};
		}
		(void) ::write(fd, data.constData(), static_cast<size_t>(data.size()));
		QByteArray out;
		char buf[512];
		for (ssize_t n; (n = ::read(fd, buf, sizeof(buf))) > 0;) out.append(buf, n);
		::close(fd);
		return out;
	}

	static void setTime(const QString& path, int seconds) {
		const timespec times[2] = {{seconds, 0}, {seconds, 0}};
		::utimensat(AT_FDCWD, path.toLocal8Bit().constData(), times, 0);
	}

private slots:
	void initTestCase() {
		QVERIFY(this->mRuntime.isValid());
		qputenv("XDG_RUNTIME_DIR", this->mRuntime.path().toUtf8());
	}

	void cleanup() {
		QDir(RemoteControl::socketDirectory()).removeRecursively();
	}

	void requestAndAnswerTravel() {
		RemoteControl server;
		QVERIFY(QFile::exists(server.socketPath()));
		QObject::connect(&server, &RemoteControl::requested, &server, [&server](int id, const QVariantMap& request) {
			server.reply(id, {{"ok", true}, {"echo", request.value("action")}, {"cwd", request.value("cwd")}});
		});
		auto answer = sendAsync({{"action", "new-tab"}, {"cwd", "/tmp"}});
		const auto reply = QJsonDocument::fromJson(wait(answer)).object();
		QVERIFY(reply.value("ok").toBool());
		QCOMPARE(reply.value("echo").toString(), QString("new-tab"));
		QCOMPARE(reply.value("cwd").toString(), QString("/tmp"));
	}

	void noWindowIsAnError() {
		QString error;
		QVERIFY(RemoteControl::send({{"action", "list-tabs"}}, 0, &error, 500).isEmpty());
		QVERIFY(!error.isEmpty());
	}

	void staleSocketsOfDeadProcessesGo() {
		RemoteControl server;
		QObject::connect(&server, &RemoteControl::requested, &server, [&server](int id, const QVariantMap&) {
			server.reply(id, {{"ok", true}});
		});
		// A socket file nobody listens on, newer than the live one, from a pid that no longer runs.
		const auto stale = RemoteControl::socketDirectory() + "/999999999.sock";
		QFile file(stale);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.close();
		auto answer = sendAsync({{"action", "list-tabs"}});
		QVERIFY(QJsonDocument::fromJson(wait(answer)).object().value("ok").toBool());
		QVERIFY(!QFile::exists(stale));
	}

	void theWindowFocusedLastAnswers() {
		RemoteControl mine;
		QObject::connect(&mine, &RemoteControl::requested, &mine, [&mine](int id, const QVariantMap&) {
			mine.reply(id, {{"ok", true}, {"who", "mine"}});
		});
		// Another window: a plain listener under the pid of a process that runs (our parent).
		const auto otherPath = RemoteControl::socketDirectory() + QStringLiteral("/%1.sock").arg(::getppid());
		const int listener = listenAt(otherPath);
		QVERIFY(listener >= 0);
		auto other = std::async(std::launch::async, [listener] { answerOnce(listener, R"({"ok":true,"who":"other"})"); });

		setTime(mine.socketPath(), 100);
		setTime(otherPath, 200); // focused last
		auto first = sendAsync({{"action", "list-tabs"}});
		QCOMPARE(QJsonDocument::fromJson(wait(first)).object().value("who").toString(), QString("other"));
		other.get();

		setTime(mine.socketPath(), 300);
		auto second = sendAsync({{"action", "list-tabs"}});
		QCOMPARE(QJsonDocument::fromJson(wait(second)).object().value("who").toString(), QString("mine"));
		::close(listener);
		QFile::remove(otherPath);
	}

	void aGivenWindowIsAskedOrNothing() {
		RemoteControl server;
		QObject::connect(&server, &RemoteControl::requested, &server, [&server](int id, const QVariantMap&) {
			server.reply(id, {{"ok", true}});
		});
		auto mine = sendAsync({{"action", "list-tabs"}}, QCoreApplication::applicationPid());
		QVERIFY(QJsonDocument::fromJson(wait(mine)).object().value("ok").toBool());

		QString error;
		auto other = sendAsync({{"action", "list-tabs"}}, 999999998, &error);
		QVERIFY(wait(other).isEmpty());
		QVERIFY(error.contains("999999998"));
	}

	void broadcastReachesTheOtherWindowsOnly() {
		RemoteControl mine;
		QSignalSpy own(&mine, &RemoteControl::requested);
		const auto otherPath = RemoteControl::socketDirectory() + QStringLiteral("/%1.sock").arg(::getppid());
		const int listener = listenAt(otherPath);
		QVERIFY(listener >= 0);
		auto heard = std::async(std::launch::async, [listener] {
			const int c = ::accept(listener, nullptr, nullptr);
			char buf[512];
			const auto n = ::read(c, buf, sizeof(buf));
			(void) ::write(c, "{\"ok\":true}\n", 12);
			::close(c);
			return QByteArray(buf, n > 0 ? n : 0);
		});
		mine.broadcast({{"action", "zoom"}, {"percent", 150}});
		const auto request = QJsonDocument::fromJson(wait(heard).trimmed()).object();
		QCOMPARE(request.value("action").toString(), QString("zoom"));
		QCOMPARE(request.value("percent").toInt(), 150);
		QTest::qWait(50);
		QCOMPARE(own.count(), 0);
		::close(listener);
		QFile::remove(otherPath);
	}

	void socketIsPrivate() {
		RemoteControl server;
		struct stat st {};
		QCOMPARE(::stat(RemoteControl::socketDirectory().toLocal8Bit().constData(), &st), 0);
		QCOMPARE(st.st_mode & 0777, 0700u);
	}

	void invalidRequestsGetAnError() {
		RemoteControl server;
		QSignalSpy spy(&server, &RemoteControl::requested);
		const auto path = server.socketPath();
		auto answer = std::async(std::launch::async, [path] { return rawExchange(path, "not json\n"); });
		QVERIFY(wait(answer).contains("invalid request"));
		QCOMPARE(spy.count(), 0);
	}
};

QTEST_GUILESS_MAIN(TstRemoteControl)
#include "tst_remotecontrol.moc"
