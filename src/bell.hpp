#pragma once

#include <atomic>

#include <QObject>
#include <QThreadPool>

struct ca_context;

// What a program's bell does outside the terminal, for the UI: ask for attention through the
// compositor, and play the desktop's bell sound.
class Bell: public QObject {
	Q_OBJECT

public:
	explicit Bell(QObject* parent = nullptr);
	~Bell() override;
	Q_DISABLE_COPY_MOVE(Bell)

	// Marks the window as urgent until it gets the focus. Does nothing while it has it.
	Q_INVOKABLE void alert();
	// Plays the sound theme's bell without waiting for it.
	Q_INVOKABLE void play();

private:
	QThreadPool mPool;                // one thread: reaching the sound server can take a while
	std::atomic<bool> mBusy = false;  // a sound is being handed over, further ones are dropped
	ca_context* mContext = nullptr;   // made on first use, only touched on the pool's thread
};
