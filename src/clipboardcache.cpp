#include "clipboardcache.hpp"

#include <QGuiApplication>

ClipboardCache& ClipboardCache::instance() {
	static auto* cache = new ClipboardCache; // NOLINT: lives as long as the app
	return *cache;
}

ClipboardCache::ClipboardCache() {
	QObject::connect(QGuiApplication::clipboard(), &QClipboard::changed, this, &ClipboardCache::refresh);
	this->refresh(QClipboard::Clipboard);
	this->refresh(QClipboard::Selection);
}

void ClipboardCache::refresh(QClipboard::Mode mode) {
	const auto* clipboard = QGuiApplication::clipboard();
	if (mode != QClipboard::Clipboard && (mode != QClipboard::Selection || !clipboard->supportsSelection())) return;
	const auto text = clipboard->text(mode);
	const std::lock_guard lock(this->mMutex);
	(mode == QClipboard::Clipboard ? this->mClipboard : this->mSelection) = text;
}

QString ClipboardCache::text(QClipboard::Mode mode) const {
	const std::lock_guard lock(this->mMutex);
	return mode == QClipboard::Clipboard ? this->mClipboard : this->mSelection;
}
