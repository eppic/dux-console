#include "closeguard.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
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

void CloseGuard::setWindow(QWindow* window) {
	if (window == sWindow) return;
	sWindow = window;
	emit this->windowChanged();
}

QWindow* CloseGuard::mainWindow() {
	if (sWindow) return sWindow;
	for (auto* window: QGuiApplication::topLevelWindows()) {
		if (window->isVisible() && !window->transientParent()) return window;
	}
	return nullptr;
}

bool CloseGuard::eventFilter(QObject* watched, QEvent* event) {
	if (this->mArmed && event->type() == QEvent::Close && watched->isWindowType()) {
		auto* window = static_cast<QWindow*>(watched);
		// Popups and other windows close as usual.
		if (sWindow ? window == sWindow : !window->transientParent()) {
			event->ignore();
			emit this->closeRequested();
			return true;
		}
	}
	return QObject::eventFilter(watched, event);
}
