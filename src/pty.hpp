#pragma once

#include <QByteArray>
#include <QObject>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <thread>
#include <sys/types.h>

// A child process on a pseudo terminal. Output is read on a thread of its own, so a slow UI
// never holds the program back; writes, resizing and the exit go through the UI thread.
class Pty: public QObject {
	Q_OBJECT

public:
	// Gets every chunk the program writes, on the reader thread.
	using Sink = std::function<void(const char* data, size_t len)>;

	explicit Pty(QObject* parent = nullptr);
	~Pty() override;

	Q_DISABLE_COPY_MOVE(Pty)

	// `extraEnv` entries are KEY=VALUE and override the inherited environment.
	bool start(
	    const QString& program,
	    const QStringList& args,
	    const QString& workingDirectory,
	    const QStringList& extraEnv,
	    int cols,
	    int rows
	);
	void resize(int cols, int rows, int pixelWidth, int pixelHeight);
	void write(const QByteArray& data);
	void hangup();
	// Must be set before start().
	void setSink(Sink sink) { this->mSink = std::move(sink); }
	// Ends the reader thread after it passed on what is still waiting; the sink is not called
	// after this returns. Must not be called while the sink's caller waits on the caller.
	void stopReading();

	[[nodiscard]] bool running() const { return this->mPid > 0; }
	[[nodiscard]] pid_t pid() const { return this->mPid; }
	// The shell someone types in: the started one, or one started inside it (zsh in fish, nix-shell)
	// as long as that has the terminal's foreground or runs a command there. `isShell` tells whether
	// a process is a shell with a prompt.
	[[nodiscard]] pid_t innermostShell(const std::function<bool(pid_t)>& isShell) const;
	// True when the started program owns the terminal and has nothing running in the
	// foreground: for a shell, that means it sits at its prompt.
	[[nodiscard]] bool idleInForeground() const;
	// Names of the commands the child runs in the terminal's foreground, oldest first; empty
	// while a shell waits at its prompt. Background jobs do not count.
	[[nodiscard]] QStringList foregroundCommands() const;

	// The names of each process in the foreground (see programs::namesOf), oldest first, without the
	// shells among them. For another program than a shell the started one counts too.
	[[nodiscard]] QList<QStringList> foregroundPrograms(const QStringList& shells) const;

	// The program reads a line without showing it, as password prompts do: echo is off, but not line
	// editing (shells and editors turn both off). Checked a few times a second.
	[[nodiscard]] bool passwordInput() const { return this->mPasswordInput; }

signals:
	void passwordInputChanged();
	void finished(int exitCode);

private:
	struct Process {
		pid_t pid;
		QString name;
	};

	[[nodiscard]] QList<Process> foregroundProcesses() const;
	void readLoop();
	// Reads until nothing is waiting; false once the program's side is closed.
	bool drain(char* buf, size_t size);
	void onWritable();
	void poll();
	void reap();
	void setPasswordInput(bool v);

	int mFd = -1;
	pid_t mPid = -1;
	bool mPasswordInput = false;
	int mWake[2] = {-1, -1}; // wakes the reader to stop it
	std::thread mReader;
	Sink mSink;
	QSocketNotifier* mWriteNotifier = nullptr;
	QTimer mPoll;
	QByteArray mPending;
};
