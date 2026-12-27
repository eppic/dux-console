#include "remotecontrol.hpp"

#include "closeguard.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <vector>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QTimer>
#include <QWindow>

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

QStringList gCommand;
QString gDirectory;
QString gTitle;

constexpr qsizetype MaxRequest = 1 << 20;
constexpr int BroadcastTimeoutMs = 2000; // a window that does not answer by then is left alone

} // namespace

void RemoteControl::setStartup(const QStringList& command, const QString& directory, const QString& title) {
	gCommand = command;
	gDirectory = directory;
	gTitle = title;
}

QStringList RemoteControl::startupCommand() const { return gCommand; }
QString RemoteControl::startupDirectory() const { return gDirectory; }
QString RemoteControl::startupTitle() const { return gTitle; }

QString RemoteControl::socketDirectory() {
	auto base = qEnvironmentVariable("XDG_RUNTIME_DIR");
	if (base.isEmpty()) return QStringLiteral("/tmp/starch-console-%1").arg(::getuid());
	return base + QStringLiteral("/starch-console");
}

RemoteControl::RemoteControl(QObject* parent): QObject(parent) {
	const auto dir = socketDirectory();
	QDir().mkpath(dir);
	::chmod(dir.toLocal8Bit().constData(), 0700);
	this->mPath = dir + QStringLiteral("/%1.sock").arg(QCoreApplication::applicationPid());

	this->mServer = new QLocalServer(this);
	this->mServer->setSocketOptions(QLocalServer::UserAccessOption);
	QLocalServer::removeServer(this->mPath); // left behind by an earlier process with this pid
	if (!this->mServer->listen(this->mPath)) {
		qWarning("starch-console: cannot listen on %s: %s", qPrintable(this->mPath), qPrintable(this->mServer->errorString()));
		return;
	}
	QObject::connect(this->mServer, &QLocalServer::newConnection, this, &RemoteControl::onConnection);

	if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
		QObject::connect(app, &QGuiApplication::focusWindowChanged, this, [this](QWindow* window) {
			if (window) this->touch();
		});
	}
}

RemoteControl::~RemoteControl() {
	if (this->mServer) this->mServer->close();
}

void RemoteControl::touch() const {
	::utimensat(AT_FDCWD, this->mPath.toLocal8Bit().constData(), nullptr, 0);
}

void RemoteControl::onConnection() {
	while (auto* socket = this->mServer->nextPendingConnection()) {
		QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
		QObject::connect(socket, &QLocalSocket::readyRead, this, [this, socket] { this->onReadable(socket); });
	}
}

void RemoteControl::onReadable(QLocalSocket* socket) {
	if (socket->property("handled").toBool()) return;
	if (!socket->canReadLine()) {
		if (socket->bytesAvailable() > MaxRequest) socket->abort();
		return;
	}
	socket->setProperty("handled", true);
	QJsonParseError parseError {};
	const auto doc = QJsonDocument::fromJson(socket->readLine(MaxRequest).trimmed(), &parseError);
	if (!doc.isObject()) {
		socket->write(R"({"ok":false,"error":"invalid request"})" "\n");
		socket->disconnectFromServer();
		return;
	}
	const int id = this->mNextId++;
	this->mPending.insert(id, socket);
	QObject::connect(socket, &QObject::destroyed, this, [this, id] { this->mPending.remove(id); });
	emit this->requested(id, doc.object().toVariantMap());
}

void RemoteControl::reply(int id, const QVariantMap& answer) {
	auto* socket = this->mPending.take(id);
	if (!socket) return;
	socket->write(QJsonDocument(QJsonObject::fromVariantMap(answer)).toJson(QJsonDocument::Compact) + '\n');
	socket->flush(); // the app may quit right after (close-tab --force on the last tab)
	socket->disconnectFromServer();
}

void RemoteControl::broadcast(const QVariantMap& request) {
	const auto line = QJsonDocument(QJsonObject::fromVariantMap(request)).toJson(QJsonDocument::Compact) + '\n';
	const QDir dir(socketDirectory());
	for (const auto& info: dir.entryInfoList({QStringLiteral("*.sock")}, QDir::System | QDir::Files)) {
		if (info.absoluteFilePath() == QFileInfo(this->mPath).absoluteFilePath()) continue;
		auto* socket = new QLocalSocket(this);
		QObject::connect(socket, &QLocalSocket::connected, socket, [socket, line] { socket->write(line); });
		// The answer means it was heard; nobody waits for it.
		QObject::connect(socket, &QLocalSocket::readyRead, socket, [socket] { socket->disconnectFromServer(); });
		QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
		QObject::connect(socket, &QLocalSocket::errorOccurred, socket, &QObject::deleteLater);
		QTimer::singleShot(BroadcastTimeoutMs, socket, &QObject::deleteLater);
		socket->connectToServer(info.absoluteFilePath());
	}
}

void RemoteControl::activateWindow(const QString& token) {
	auto* window = CloseGuard::mainWindow();
	if (!window) return;
	// Qt's Wayland backend hands this token to xdg-activation and clears it.
	if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
	window->requestActivate();
	qunsetenv("XDG_ACTIVATION_TOKEN");
}

void RemoteControl::openWindow(const QString& directory) {
	// An update while this window is open replaces the binary; the path then leads to the new one.
	auto program = QFile::symLinkTarget(QStringLiteral("/proc/self/exe"));
	if (program.endsWith(QLatin1String(" (deleted)"))) program.chop(10);
	QProcess process;
	process.setProgram(program);
	if (!directory.isEmpty()) process.setArguments({QStringLiteral("--working-directory=") + directory});
	process.setStandardInputFile(QProcess::nullDevice());
	process.setStandardOutputFile(QProcess::nullDevice());
	process.setStandardErrorFile(QProcess::nullDevice());
	if (!process.startDetached()) qWarning("Cannot open a window: %s", qPrintable(process.errorString()));
}

// ---- client -----------------------------------------------------------------

namespace {

// Connects to a unix socket; -1 when nobody listens there.
int connectTo(const QString& path) {
	const auto bytes = path.toLocal8Bit();
	sockaddr_un addr {};
	addr.sun_family = AF_UNIX;
	if (static_cast<size_t>(bytes.size()) >= sizeof(addr.sun_path)) return -1;
	std::memcpy(addr.sun_path, bytes.constData(), static_cast<size_t>(bytes.size()));
	const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0) return -1;
	if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
		::close(fd);
		return -1;
	}
	return fd;
}

bool processAlive(qint64 pid) {
	return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
}

} // namespace

QByteArray RemoteControl::send(const QJsonObject& request, qint64 window, QString* error, int timeoutMs) {
	const QDir dir(socketDirectory());
	struct Candidate {
		QString path;
		QDateTime touched;
	};
	std::vector<Candidate> candidates;
	for (const auto& info: dir.entryInfoList({QStringLiteral("*.sock")}, QDir::System | QDir::Files)) {
		bool ok = false;
		const auto pid = info.completeBaseName().toLongLong(&ok);
		if (!ok) continue;
		if (!processAlive(pid)) { // its window crashed or was killed
			QFile::remove(info.absoluteFilePath());
			continue;
		}
		if (window > 0 && pid != window) continue;
		candidates.push_back({info.absoluteFilePath(), info.lastModified()});
	}
	std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.touched > b.touched; });

	int fd = -1;
	for (const auto& c: candidates) {
		fd = connectTo(c.path);
		if (fd >= 0) break;
	}
	if (fd < 0) {
		*error = window > 0 ? QStringLiteral("no window with process id %1").arg(window) : QStringLiteral("no running window");
		return {};
	}

	auto data = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
	for (qsizetype sent = 0; sent < data.size();) {
		const auto n = ::write(fd, data.constData() + sent, static_cast<size_t>(data.size() - sent));
		if (n < 0 && errno == EINTR) continue;
		if (n <= 0) {
			::close(fd);
			*error = QStringLiteral("the window closed the connection");
			return {};
		}
		sent += n;
	}

	QByteArray answer;
	char buf[4096];
	for (;;) {
		pollfd p {fd, POLLIN, 0};
		const int r = ::poll(&p, 1, timeoutMs);
		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) {
			::close(fd);
			*error = QStringLiteral("the window did not answer");
			return {};
		}
		const auto n = ::read(fd, buf, sizeof(buf));
		if (n < 0 && errno == EINTR) continue;
		if (n <= 0) break;
		answer.append(buf, n);
		if (answer.contains('\n')) break;
	}
	::close(fd);
	answer = answer.trimmed();
	if (answer.isEmpty()) *error = QStringLiteral("the window did not answer");
	return answer;
}

QString RemoteControl::appVersion() {
	return QStringLiteral(STARCH_CONSOLE_VERSION);
}
