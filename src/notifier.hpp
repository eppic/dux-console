#pragma once

#include <QHash>
#include <QObject>
#include <QString>

// Desktop notifications of the tabs (org.freedesktop.Notifications), one per tab at most.
class Notifier: public QObject {
	Q_OBJECT

public:
	explicit Notifier(QObject* parent = nullptr);
	~Notifier() override;
	Q_DISABLE_COPY_MOVE(Notifier)

	// Shows a notification for a tab in place of its last one. Both texts are plain text.
	Q_INVOKABLE void show(int tabId, const QString& summary, const QString& body);
	// Takes the tab's notification away, if there is one.
	Q_INVOKABLE void close(int tabId);

signals:
	// The notification of a tab was clicked. The token lets the window come forward; it is empty
	// if the notification server sends none.
	void activated(int tabId, const QString& token);

private slots:
	void onActionInvoked(uint id, const QString& action);
	void onActivationToken(uint id, const QString& token);
	void onClosed(uint id, uint reason);

private:
	static void closeId(uint id);

	QHash<int, uint> mShown;         // tab -> the server's id
	QHash<int, int> mLatest;         // tab -> its last call that is not answered yet
	QHash<uint, QString> mTokens;    // arrive before the click they belong to
	int mNextCall = 1;
};
