#pragma once

#include <QObject>
#include <QPointer>
#include <QWindow>

// Lets the UI ask before a window closes. While armed, a close request for a top-level window
// (the compositor's close, for one) is held back and reported through closeRequested; the UI
// then disarms the guard and quits, or leaves everything as it was.
class CloseGuard: public QObject {
	Q_OBJECT
	Q_PROPERTY(bool armed READ armed WRITE setArmed NOTIFY armedChanged)
	// The window with the terminals; others (the settings) close without a question.
	Q_PROPERTY(QWindow* window READ window WRITE setWindow NOTIFY windowChanged)

public:
	explicit CloseGuard(QObject* parent = nullptr);

	[[nodiscard]] bool armed() const { return this->mArmed; }
	void setArmed(bool armed);
	[[nodiscard]] QWindow* window() const { return sWindow; }
	void setWindow(QWindow* window);
	// The window with the terminals, or the first one on screen until it is known.
	[[nodiscard]] static QWindow* mainWindow();

signals:
	void armedChanged();
	void windowChanged();
	void closeRequested();

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	static inline QPointer<QWindow> sWindow;
	bool mArmed = false;
};
