#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

class QLocalServer;
class QLocalSocket;

// Lets other programs drive a running window: every window listens on
// $XDG_RUNTIME_DIR/starch-console/<pid>.sock for one JSON line per connection and answers
// with one JSON line. The file's time marks when the window last had focus, so callers
// reach the window used last.
class RemoteControl: public QObject {
	Q_OBJECT
	// What the command line asked the first tab to run.
	Q_PROPERTY(QStringList startupCommand READ startupCommand CONSTANT)
	Q_PROPERTY(QString startupDirectory READ startupDirectory CONSTANT)
	Q_PROPERTY(QString startupTitle READ startupTitle CONSTANT)

public:
	explicit RemoteControl(QObject* parent = nullptr);
	~RemoteControl() override;

	static void setStartup(const QStringList& command, const QString& directory, const QString& title);
	static QString socketDirectory();

	[[nodiscard]] QStringList startupCommand() const;
	[[nodiscard]] QString startupDirectory() const;
	[[nodiscard]] QString startupTitle() const;
	[[nodiscard]] QString socketPath() const { return this->mPath; }

	// Answers request `id`; the UI calls it once per requested().
	Q_INVOKABLE void reply(int id, const QVariantMap& answer);
	// Sends `request` to every other running window without waiting for their answers.
	Q_INVOKABLE void broadcast(const QVariantMap& request);
	// Brings the window forward, with the caller's activation token when it sent one.
	Q_INVOKABLE void activateWindow(const QString& token);
	// Starts another window as its own process, in `directory` or, if empty, the configured one.
	Q_INVOKABLE void openWindow(const QString& directory);
	// The version of the app.
	Q_INVOKABLE [[nodiscard]] QString version() const { return appVersion(); }
	[[nodiscard]] static QString appVersion();

	// Blocking client side, for a second process: sends `request` to the window of `window`
	// (a pid), or to the one focused last, and returns its answer. Empty with `error` set
	// when no window answers.
	static QByteArray send(const QJsonObject& request, qint64 window, QString* error, int timeoutMs = 5000);

signals:
	void requested(int id, const QVariantMap& request);

private:
	void onConnection();
	void onReadable(QLocalSocket* socket);
	void touch() const;

	QLocalServer* mServer = nullptr;
	QString mPath;
	QHash<int, QLocalSocket*> mPending;
	int mNextId = 1;
};
