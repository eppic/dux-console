#include "notifier.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QVariantMap>

namespace {
const auto Service = QStringLiteral("org.freedesktop.Notifications");
const auto Path = QStringLiteral("/org/freedesktop/Notifications");
const auto Interface = QStringLiteral("org.freedesktop.Notifications");
const auto AppId = QStringLiteral("io.github.eppic.dux-console");
constexpr int MaxBody = 200;
} // namespace

Notifier::Notifier(QObject* parent): QObject(parent) {
	auto bus = QDBusConnection::sessionBus();
	if (!bus.isConnected()) return;
	bus.connect(Service, Path, Interface, QStringLiteral("ActionInvoked"), this, SLOT(onActionInvoked(uint, QString)));
	bus.connect(Service, Path, Interface, QStringLiteral("ActivationToken"), this, SLOT(onActivationToken(uint, QString)));
	bus.connect(Service, Path, Interface, QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint, uint)));
}

// Nobody would answer a click any more.
Notifier::~Notifier() {
	for (const auto id: std::as_const(this->mShown)) closeId(id);
}

void Notifier::show(int tabId, const QString& summary, const QString& body) {
	auto bus = QDBusConnection::sessionBus();
	if (!bus.isConnected()) return;
	auto text = body;
	if (text.size() > MaxBody) text = text.left(MaxBody - 1) + QChar(0x2026);

	auto call = QDBusMessage::createMethodCall(Service, Path, Interface, QStringLiteral("Notify"));
	const QVariantMap hints {{QStringLiteral("desktop-entry"), AppId}};
	// The body is markup by the specification.
	call << QStringLiteral("Console") << this->mShown.value(tabId, 0U) << AppId << summary << text.toHtmlEscaped()
	     << QStringList {QStringLiteral("default"), QStringLiteral("Open")} << hints << -1;

	const int number = this->mNextCall++;
	this->mLatest[tabId] = number;
	auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
	QObject::connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, tabId, number] {
		watcher->deleteLater();
		const QDBusPendingReply<uint> reply = *watcher;
		const bool latest = this->mLatest.value(tabId) == number;
		if (latest) this->mLatest.remove(tabId);
		if (!reply.isValid()) {
			qWarning().noquote() << "Cannot show a notification:" << reply.error().message();
			return;
		}
		// Closed or replaced before the server told its id.
		if (!latest) closeId(reply.value());
		else this->mShown[tabId] = reply.value();
	});
}

void Notifier::close(int tabId) {
	this->mLatest.remove(tabId);
	if (const auto id = this->mShown.take(tabId)) closeId(id);
}

void Notifier::closeId(uint id) {
	auto call = QDBusMessage::createMethodCall(Service, Path, Interface, QStringLiteral("CloseNotification"));
	call << id;
	QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
}

// The signals tell of every program's notifications.
void Notifier::onActivationToken(uint id, const QString& token) {
	if (this->mShown.key(id, -1) >= 0) this->mTokens[id] = token;
}

void Notifier::onActionInvoked(uint id, const QString& /*action*/) {
	const int tabId = this->mShown.key(id, -1);
	if (tabId >= 0) emit this->activated(tabId, this->mTokens.take(id));
}

void Notifier::onClosed(uint id, uint /*reason*/) {
	this->mTokens.remove(id);
	const int tabId = this->mShown.key(id, -1);
	if (tabId >= 0) this->mShown.remove(tabId);
}
