#pragma once

#include <QClipboard>
#include <QObject>
#include <QString>
#include <mutex>

// A copy of the clipboard's text that any thread can read. Made on the UI thread by the first
// terminal that lets its program read the clipboard; until then nothing is copied.
class ClipboardCache: public QObject {
	Q_OBJECT

public:
	static ClipboardCache& instance();

	[[nodiscard]] QString text(QClipboard::Mode mode) const;

private:
	ClipboardCache();
	void refresh(QClipboard::Mode mode);

	mutable std::mutex mMutex;
	QString mClipboard;
	QString mSelection;
};
