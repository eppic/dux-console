#include "pty.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <QDir>
#include <QFile>

#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "programs.hpp"

extern char** environ; // NOLINT

namespace {

// Variables that only make sense for this app's own UI process.
bool dropFromChildEnv(const std::string& name) {
	return name.rfind("QS_", 0) == 0 || name == "QSG_RENDER_LOOP" || name == "QT_QUICK_CONTROLS_STYLE"
	    || name == "QT_WAYLAND_DISABLE_WINDOWDECORATION" || name == "DUX_CONSOLE_SHELL";
}

} // namespace

Pty::Pty(QObject* parent): QObject(parent) {
	this->mPoll.setInterval(200);
	QObject::connect(&this->mPoll, &QTimer::timeout, this, &Pty::poll);
}

Pty::~Pty() {
	this->stopReading();
	if (this->mPid > 0) {
		::kill(this->mPid, SIGHUP);
		int st = 0;
		::waitpid(this->mPid, &st, WNOHANG);
	}
	if (this->mFd >= 0) ::close(this->mFd);
}

void Pty::stopReading() {
	if (!this->mReader.joinable()) return;
	const char wake = 1;
	while (::write(this->mWake[1], &wake, 1) < 0 && errno == EINTR) {}
	this->mReader.join();
	::close(this->mWake[0]);
	::close(this->mWake[1]);
	this->mWake[0] = this->mWake[1] = -1;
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

	if (::pipe2(this->mWake, O_CLOEXEC) == 0) {
		this->mReader = std::thread([this] { this->readLoop(); });
	}
	delete this->mWriteNotifier; // of a program that ended before
	this->mPending.clear();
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

bool Pty::drain(char* buf, size_t size) {
	while (true) {
		const auto n = ::read(this->mFd, buf, size);
		if (n > 0) {
			if (this->mSink) this->mSink(buf, static_cast<size_t>(n));
		} else if (n < 0 && errno == EINTR) {
			continue;
		} else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			return true;
		} else {
			return false; // EOF or EIO: the child side is gone
		}
	}
}

void Pty::readLoop() {
	static constexpr size_t BufSize = 65536;
	std::vector<char> buf(BufSize);
	pollfd fds[2] = {{this->mFd, POLLIN, 0}, {this->mWake[0], POLLIN, 0}};
	while (true) {
		if (::poll(fds, 2, -1) < 0) {
			if (errno == EINTR) continue;
			break;
		}
		if (fds[1].revents) {
			// Asked to stop: pass on what the program wrote before it went.
			this->drain(buf.data(), BufSize);
			return;
		}
		if (fds[0].revents && !this->drain(buf.data(), BufSize)) break;
	}
	QMetaObject::invokeMethod(this, &Pty::reap, Qt::QueuedConnection);
	// Stay until stopReading() so it can always join.
	pollfd wake = {this->mWake[0], POLLIN, 0};
	while (::poll(&wake, 1, -1) < 0 && errno == EINTR) {}
}

void Pty::poll() {
	if (this->mPid <= 0) return;
	int st = 0;
	const auto r = ::waitpid(this->mPid, &st, WNOHANG);
	if (r == this->mPid) {
		this->mPid = -1;
		this->mPoll.stop();
		// The reader passes on output written just before the exit.
		this->stopReading();
		if (this->mFd >= 0) {
			::close(this->mFd);
			this->mFd = -1;
		}
		this->setPasswordInput(false);
		const int code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
		emit this->finished(code);
		return;
	}
	termios mode {};
	if (this->mFd >= 0 && ::tcgetattr(this->mFd, &mode) == 0) {
		this->setPasswordInput((mode.c_lflag & ICANON) && !(mode.c_lflag & ECHO));
	}
}

void Pty::setPasswordInput(bool v) {
	if (v == this->mPasswordInput) return;
	this->mPasswordInput = v;
	emit this->passwordInputChanged();
}

void Pty::reap() {
	if (this->mWriteNotifier) this->mWriteNotifier->setEnabled(false);
	// The poll timer collects the exit status; if the child is still around
	// (it closed the tty without exiting) it goes on polling.
	this->poll();
}

void Pty::hangup() {
	if (this->mPid > 0) ::kill(this->mPid, SIGHUP);
}

namespace {

// Reads the name and process group from /proc/<pid>/stat; the name may hold spaces and parentheses.
bool readStat(pid_t pid, QString* name, pid_t* group, pid_t* parent = nullptr) {
	QFile file(QStringLiteral("/proc/%1/stat").arg(pid));
	if (!file.open(QIODevice::ReadOnly)) return false;
	const auto stat = file.readAll();
	const auto open = stat.indexOf('(');
	const auto close = stat.lastIndexOf(')');
	if (open < 0 || close < open) return false;
	// after the name: state ppid pgrp ...
	const auto fields = stat.mid(close + 2).split(' ');
	if (fields.size() < 3) return false;
	*name = QString::fromUtf8(stat.mid(open + 1, close - open - 1));
	*group = static_cast<pid_t>(fields.at(2).toInt());
	if (parent) *parent = static_cast<pid_t>(fields.at(1).toInt());
	return true;
}

} // namespace

pid_t Pty::innermostShell(const std::function<bool(pid_t)>& isShell) const {
	if (this->mFd < 0 || this->mPid <= 0) return this->mPid;
	const pid_t group = tcgetpgrp(this->mFd);
	if (group <= 0 || group == this->mPid) return this->mPid;

	QString name;
	pid_t unused = 0;
	pid_t pid = group;
	if (!readStat(pid, &name, &unused)) {
		// The first command of a pipeline may be gone already; the others have the same parent.
		pid = 0;
		for (const auto& entry: QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
			bool ok = false;
			const auto other = static_cast<pid_t>(entry.toInt(&ok));
			if (ok && getpgid(other) == group) {
				pid = other;
				break;
			}
		}
	}
	while (pid > 1 && pid != this->mPid) {
		if (isShell(pid)) return pid;
		pid_t parent = 0;
		if (!readStat(pid, &name, &unused, &parent)) break;
		pid = parent;
	}
	return this->mPid;
}

QList<Pty::Process> Pty::foregroundProcesses() const {
	if (this->mFd < 0 || this->mPid <= 0) return {};
	// With job control the shell hands the terminal to the job's process group; without it,
	// commands stay in the shell's own group.
	const pid_t foreground = tcgetpgrp(this->mFd);
	const pid_t group = foreground > 0 ? foreground : this->mPid;

	std::vector<pid_t> pids;
	for (const auto& entry: QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
		bool ok = false;
		const auto pid = static_cast<pid_t>(entry.toInt(&ok));
		if (ok && getpgid(pid) == group) pids.push_back(pid);
	}
	std::sort(pids.begin(), pids.end());

	QList<Process> processes;
	for (const auto pid: pids) {
		QString name;
		pid_t statGroup = 0;
		if (readStat(pid, &name, &statGroup) && statGroup == group) processes.append({pid, name});
	}
	return processes;
}

QStringList Pty::foregroundCommands() const {
	QStringList names;
	for (const auto& process: this->foregroundProcesses()) {
		if (process.pid != this->mPid && !names.contains(process.name)) names.append(process.name);
	}
	return names;
}

QList<QStringList> Pty::foregroundPrograms(const QStringList& shells) const {
	QList<QStringList> found;
	for (const auto& process: this->foregroundProcesses()) {
		if (shells.contains(process.name)) continue;
		QFile cmdline(QStringLiteral("/proc/%1/cmdline").arg(process.pid));
		found.append(programs::namesOf(process.name, cmdline.open(QIODevice::ReadOnly) ? cmdline.readAll() : QByteArray()));
	}
	return found;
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
