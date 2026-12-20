#include "closeguard.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QWindow>

CloseGuard::CloseGuard(QObject* parent): QObject(parent) {
	// Created by the QML engine, so the application exists by now.
	if (auto* app = QCoreApplication::instance()) app->installEventFilter(this);
}

void CloseGuard::setArmed(bool armed) {
	if (armed == this->mArmed) return;
	this->mArmed = armed;
	emit this->armedChanged();
}

bool CloseGuard::eventFilter(QObject* watched, QEvent* event) {
	if (this->mArmed && event->type() == QEvent::Close && watched->isWindowType()) {
		auto* window = static_cast<QWindow*>(watched);
		// Popups and other transient windows close as usual.
		if (!window->transientParent()) {
			event->ignore();
			emit this->closeRequested();
			return true;
		}
	}
	return QObject::eventFilter(watched, event);
}
