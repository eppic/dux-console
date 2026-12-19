#pragma once

#include <QByteArray>
#include <QObject>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>
#include <sys/types.h>

// A child process on a pseudo terminal.
class Pty: public QObject {
	Q_OBJECT

public:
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

	[[nodiscard]] bool running() const { return this->mPid > 0; }
	[[nodiscard]] pid_t pid() const { return this->mPid; }
	// True when the started program owns the terminal and has nothing running in the
	// foreground: for a shell, that means it sits at its prompt.
	[[nodiscard]] bool idleInForeground() const;

signals:
	void data(const QByteArray& bytes);
	void finished(int exitCode);

private:
	void onReadable();
	void onWritable();
	void poll();
	void reap();

	int mFd = -1;
	pid_t mPid = -1;
	QSocketNotifier* mReadNotifier = nullptr;
	QSocketNotifier* mWriteNotifier = nullptr;
	QTimer mPoll;
	QByteArray mPending;
};
