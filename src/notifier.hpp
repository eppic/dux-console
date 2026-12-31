#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <functional>
#include <optional>

class QTimer;

// Desktop notifications of the tabs (org.freedesktop.Notifications). All texts are plain text.
class Notifier: public QObject {
	Q_OBJECT

public:
	explicit Notifier(QObject* parent = nullptr);
	~Notifier() override;
	Q_DISABLE_COPY_MOVE(Notifier)

	// About a command that ended, in place of the tab's last one of this kind.
	Q_INVOKABLE void showCommand(int tabId, const QString& summary, const QString& body);
	// From a program, which may send any number: different ones stay next to each other, but no more
	// than one per second and tab is shown. Of those that come faster, the newest one is, later.
	Q_INVOKABLE void showProgram(int tabId, const QString& summary, const QString& body);
	// A program waits for a password; taken away again once it does not.
	Q_INVOKABLE void showPassword(int tabId, const QString& summary, const QString& body);
	Q_INVOKABLE void closePassword(int tabId);
	// A program reported that it waits, is done or failed. Takes the place of what the tab's programs
	// sent in the last moment, which then says the same, if `body` has something to tell.
	Q_INVOKABLE void showStatus(int tabId, const QString& summary, const QString& body);
	Q_INVOKABLE void closeStatus(int tabId);
	// Takes all notifications of a tab away.
	Q_INVOKABLE void close(int tabId);

signals:
	// A notification of a tab was clicked. The token lets the window come forward; it is empty
	// if the notification server sends none.
	void activated(int tabId, const QString& token);

private slots:
	void onActionInvoked(uint id, const QString& action);
	void onActivationToken(uint id, const QString& token);
	void onClosed(uint id, uint reason);

private:
	struct Text {
		QString summary;
		QString body;
	};
	struct Entry {
		int tabId = 0;
		QString key;    // one with the same key replaces it; empty for commands, PasswordKey for passwords, StatusKey
		int number = 0; // counts up, to find the oldest
		qint64 time = 0; // in ms, of mClock
	};
	struct Flow {
		QTimer* pause = nullptr; // runs for a second after each one shown
		std::optional<Text> waiting;
	};

	void send(int tabId, const QString& key, const Text& text);
	void closeWhere(const std::function<bool(const Entry&)>& matches);
	void dropOldest(int tabId);
	static void closeId(uint id);

	QHash<uint, Entry> mShown;    // by the server's id
	QHash<int, Entry> mCalls;     // by number: sent, but the server did not tell the id yet
	QHash<uint, QString> mTokens; // arrive before the click they belong to
	QHash<int, Flow> mFlows;      // by tab
	int mNextNumber = 1;
	QElapsedTimer mClock;
};
