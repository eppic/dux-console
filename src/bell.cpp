#include "bell.hpp"

#include <canberra.h>

#include <QDebug>
#include <QGuiApplication>
#include <QWindow>

Bell::Bell(QObject* parent): QObject(parent) { this->mPool.setMaxThreadCount(1); }

Bell::~Bell() {
	this->mPool.waitForDone();
	if (this->mContext) ca_context_destroy(this->mContext);
}

void Bell::alert() {
	for (auto* window: QGuiApplication::topLevelWindows()) {
		if (!window->isVisible() || window->transientParent()) continue;
		window->alert(0);
		return;
	}
}

void Bell::play() {
	if (this->mBusy.exchange(true)) return;
	this->mPool.start([this] {
		if (!this->mContext && ca_context_create(&this->mContext) == CA_SUCCESS) {
			ca_context_change_props(
			    this->mContext, CA_PROP_APPLICATION_NAME, "Console", CA_PROP_APPLICATION_ID, "io.github.eppic.starch-console", nullptr
			);
		}
		if (this->mContext) {
			const int error = ca_context_play(
			    this->mContext, 0, CA_PROP_EVENT_ID, "bell", CA_PROP_EVENT_DESCRIPTION, "Terminal bell", CA_PROP_MEDIA_ROLE, "event", nullptr
			);
			if (error != CA_SUCCESS) qWarning("Cannot play the bell sound: %s", ca_strerror(error));
		}
		this->mBusy = false;
	});
}
