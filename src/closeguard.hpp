#pragma once

#include <QObject>

// Lets the UI ask before a window closes. While armed, a close request for a top-level window
// (the compositor's close, for one) is held back and reported through closeRequested; the UI
// then disarms the guard and quits, or leaves everything as it was.
class CloseGuard: public QObject {
	Q_OBJECT
	Q_PROPERTY(bool armed READ armed WRITE setArmed NOTIFY armedChanged)

public:
	explicit CloseGuard(QObject* parent = nullptr);

	[[nodiscard]] bool armed() const { return this->mArmed; }
	void setArmed(bool armed);

signals:
	void armedChanged();
	void closeRequested();

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	bool mArmed = false;
};
