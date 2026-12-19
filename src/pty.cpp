#include "pty.hpp"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <QDir>
#include <QFile>

#include <fcntl.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ; // NOLINT

namespace {

// Variables that only make sense for this app's own UI process.
bool dropFromChildEnv(const std::string& name) {
	return name.rfind("QS_", 0) == 0 || name == "QSG_RENDER_LOOP" || name == "QT_QUICK_CONTROLS_STYLE"
	    || name == "QT_WAYLAND_DISABLE_WINDOWDECORATION" || name == "STARCH_CONSOLE_SHELL";
}

} // namespace

Pty::Pty(QObject* parent): QObject(parent) {
	this->mPoll.setInterval(200);
	QObject::connect(&this->mPoll, &QTimer::timeout, this, &Pty::poll);
}

Pty::~Pty() {
	if (this->mPid > 0) {
		::kill(this->mPid, SIGHUP);
		int st = 0;
		::waitpid(this->mPid, &st, WNOHANG);
	}
	if (this->mFd >= 0) ::close(this->mFd);
}

bool Pty::start(
    const QString& program,
    const QStringList& args,
    const QString& workingDirectory,
    const QStringList& extraEnv,
    int cols,
    int rows
) {
	if (this->mPid > 0) return false;

	// Everything the child needs is built before fork: no allocation afterwards.
	std::vector<std::string> envStore;
	for (char** e = environ; e && *e; ++e) {
		const std::string entry(*e);
		const auto name = entry.substr(0, entry.find('='));
		if (dropFromChildEnv(name)) continue;
		bool overridden = false;
		for (const auto& x: extraEnv) {
			if (x.startsWith(QString::fromStdString(name) + '=')) overridden = true;
		}
		if (!overridden) envStore.push_back(entry);
	}
	for (const auto& x: extraEnv) envStore.push_back(x.toStdString());
	std::vector<char*> envp;
	for (auto& s: envStore) envp.push_back(s.data());
	envp.push_back(nullptr);

	std::vector<std::string> argStore {program.toStdString()};
	for (const auto& a: args) argStore.push_back(a.toStdString());
	std::vector<char*> argv;
	for (auto& s: argStore) argv.push_back(s.data());
	argv.push_back(nullptr);

	const std::string cwd = workingDirectory.toStdString();
	const std::string prog = program.toStdString();

	struct winsize ws {};
	ws.ws_col = static_cast<unsigned short>(cols);
	ws.ws_row = static_cast<unsigned short>(rows);

	int fd = -1;
	const pid_t pid = ::forkpty(&fd, nullptr, nullptr, &ws);
	if (pid < 0) return false;

	if (pid == 0) {
		sigset_t set;
		sigemptyset(&set);
		sigprocmask(SIG_SETMASK, &set, nullptr);
		for (int s: {SIGPIPE, SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGCHLD}) ::signal(s, SIG_DFL);
		if (!cwd.empty()) {
			if (::chdir(cwd.c_str()) != 0) { /* stay in the inherited dir */ }
		}
		::execvpe(prog.c_str(), argv.data(), envp.data());
		::_exit(127);
	}

	this->mFd = fd;
	this->mPid = pid;
	::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
	::fcntl(fd, F_SETFD, FD_CLOEXEC);

	this->mReadNotifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
	QObject::connect(this->mReadNotifier, &QSocketNotifier::activated, this, &Pty::onReadable);
	this->mWriteNotifier = new QSocketNotifier(fd, QSocketNotifier::Write, this);
	this->mWriteNotifier->setEnabled(false);
	QObject::connect(this->mWriteNotifier, &QSocketNotifier::activated, this, &Pty::onWritable);

	this->mPoll.start();
	return true;
}

void Pty::resize(int cols, int rows, int pixelWidth, int pixelHeight) {
	if (this->mFd < 0) return;
	struct winsize ws {};
	ws.ws_col = static_cast<unsigned short>(cols);
	ws.ws_row = static_cast<unsigned short>(rows);
	ws.ws_xpixel = static_cast<unsigned short>(pixelWidth);
	ws.ws_ypixel = static_cast<unsigned short>(pixelHeight);
	::ioctl(this->mFd, TIOCSWINSZ, &ws);
}

void Pty::write(const QByteArray& data) {
	if (this->mFd < 0 || data.isEmpty()) return;
	this->mPending.append(data);
	this->onWritable();
}

void Pty::onWritable() {
	while (!this->mPending.isEmpty() && this->mFd >= 0) {
		const auto n = ::write(this->mFd, this->mPending.constData(), static_cast<size_t>(this->mPending.size()));
		if (n > 0) {
			this->mPending.remove(0, static_cast<qsizetype>(n));
		} else if (n < 0 && errno == EINTR) {
			continue;
		} else {
			break; // EAGAIN or a dead pty; the read side notices the latter
		}
	}
	if (this->mWriteNotifier) this->mWriteNotifier->setEnabled(!this->mPending.isEmpty());
}

void Pty::onReadable() {
	char buf[65536];
	while (this->mFd >= 0) {
		const auto n = ::read(this->mFd, buf, sizeof(buf));
		if (n > 0) {
			emit this->data(QByteArray(buf, static_cast<qsizetype>(n)));
		} else if (n < 0 && errno == EINTR) {
			continue;
		} else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			return;
		} else {
			// EOF or EIO: the child side is gone.
			this->reap();
			return;
		}
	}
}

void Pty::poll() {
	if (this->mPid <= 0) return;
	int st = 0;
	const auto r = ::waitpid(this->mPid, &st, WNOHANG);
	if (r == this->mPid) {
		this->mPid = -1;
		this->mPoll.stop();
		// Pick up output written just before the exit.
		this->onReadable();
		if (this->mFd >= 0) {
			::close(this->mFd);
			this->mFd = -1;
		}
		const int code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
		emit this->finished(code);
	}
}

void Pty::reap() {
	if (this->mReadNotifier) this->mReadNotifier->setEnabled(false);
	if (this->mWriteNotifier) this->mWriteNotifier->setEnabled(false);
	// The poll timer collects the exit status; if the child is still around
	// (it closed the tty without exiting) it goes on polling.
	this->poll();
}

void Pty::hangup() {
	if (this->mPid > 0) ::kill(this->mPid, SIGHUP);
}

bool Pty::idleInForeground() const {
	if (this->mFd < 0 || this->mPid <= 0) return false;
	if (tcgetpgrp(this->mFd) != this->mPid) return false;
	// A shell without job control runs its commands in its own process group.
	const auto tasks = QDir(QStringLiteral("/proc/%1/task").arg(this->mPid)).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
	for (const auto& task: tasks) {
		QFile children(QStringLiteral("/proc/%1/task/%2/children").arg(this->mPid).arg(task));
		if (!children.open(QIODevice::ReadOnly)) continue;
		for (const auto& child: QString::fromLatin1(children.readAll()).split(' ', Qt::SkipEmptyParts)) {
			if (getpgid(child.toInt()) == this->mPid) return false;
		}
	}
	return true;
}
