#pragma once

#include <QDBusVariant>
#include <QObject>

// Whether the desktop prefers a light theme, from the desktop portal. Only matters without DMS,
// which tells its mode along with the colors. Qt's own colorScheme depends on the platform theme.
class SystemTheme: public QObject {
	Q_OBJECT
	Q_PROPERTY(bool light READ light NOTIFY lightChanged)

public:
	explicit SystemTheme(QObject* parent = nullptr);

	[[nodiscard]] bool light() const { return this->mLight; }

	// The portal's color-scheme: 0 no preference, 1 dark, 2 light. GNOME says "no preference"
	// for light, so everything but dark is light.
	[[nodiscard]] static bool isLight(const QVariant& colorScheme);

signals:
	void lightChanged();

private slots:
	void settingChanged(const QString& group, const QString& key, const QDBusVariant& value);

private:
	void apply(const QVariant& colorScheme);

	bool mLight = false; // without a portal: dark
};
