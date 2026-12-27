#include "systemtheme.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace {
const auto Service = QStringLiteral("org.freedesktop.portal.Desktop");
const auto Path = QStringLiteral("/org/freedesktop/portal/desktop");
const auto Interface = QStringLiteral("org.freedesktop.portal.Settings");
const auto Group = QStringLiteral("org.freedesktop.appearance");
const auto Key = QStringLiteral("color-scheme");
} // namespace

SystemTheme::SystemTheme(QObject* parent): QObject(parent) {
	auto bus = QDBusConnection::sessionBus();
	if (!bus.isConnected()) return;
	bus.connect(Service, Path, Interface, QStringLiteral("SettingChanged"), this, SLOT(settingChanged(QString, QString, QDBusVariant)));

	// "Read" and not the newer "ReadOne", which old portals do not have.
	auto call = QDBusMessage::createMethodCall(Service, Path, Interface, QStringLiteral("Read"));
	call << Group << Key;
	auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
	QObject::connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
		const QDBusPendingReply<QDBusVariant> reply = *watcher;
		if (reply.isValid()) this->apply(QVariant::fromValue(reply.value()));
		watcher->deleteLater();
	});
}

bool SystemTheme::isLight(const QVariant& colorScheme) {
	auto value = colorScheme;
	while (value.canConvert<QDBusVariant>()) value = value.value<QDBusVariant>().variant(); // "Read" wraps it twice
	bool ok = false;
	const auto scheme = value.toUInt(&ok);
	return ok && scheme != 1;
}

void SystemTheme::settingChanged(const QString& group, const QString& key, const QDBusVariant& value) {
	if (group == Group && key == Key) this->apply(QVariant::fromValue(value));
}

void SystemTheme::apply(const QVariant& colorScheme) {
	const auto light = isLight(colorScheme);
	if (light == this->mLight) return;
	this->mLight = light;
	emit this->lightChanged();
}
