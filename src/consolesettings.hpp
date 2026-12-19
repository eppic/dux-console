#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <map>
#include <QTimer>

// The app's settings, read from ~/.config/starch-console/settings.json and
// reloaded when the file changes. Every key is optional; a missing or invalid
// value keeps its default. Empty strings mean "not set", so QML can fall back
// (for example to the DMS monospace font).
class ConsoleSettings: public QObject {
	Q_OBJECT
	Q_PROPERTY(QString configPath READ configPath CONSTANT)
	Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY changed)
	Q_PROPERTY(qreal fontSize READ fontSize NOTIFY changed)
	Q_PROPERTY(QString cursorStyle READ cursorStyle NOTIFY changed)
	Q_PROPERTY(bool cursorBlink READ cursorBlink NOTIFY changed)
	Q_PROPERTY(int scrollbackLines READ scrollbackLines NOTIFY changed)
	Q_PROPERTY(int paddingX READ paddingX NOTIFY changed)
	Q_PROPERTY(int paddingY READ paddingY NOTIFY changed)
	Q_PROPERTY(QString command READ command NOTIFY changed)
	Q_PROPERTY(QString workingDirectory READ workingDirectory NOTIFY changed)
	Q_PROPERTY(QString tabBar READ tabBar NOTIFY changed)
	Q_PROPERTY(QString newTabDirectory READ newTabDirectory NOTIFY changed)
	Q_PROPERTY(QVariantMap keybinds READ keybinds NOTIFY changed)

public:
	struct Values {
		QString fontFamily;
		qreal fontSize = 12;
		QString cursorStyle = QStringLiteral("block");
		bool cursorBlink = true;
		int scrollbackLines = 10000;
		int paddingX = 6;
		int paddingY = 6;
		QString command;
		QString workingDirectory;
		QString tabBar = QStringLiteral("always"); // always | multiple | never
		QString newTabDirectory = QStringLiteral("active"); // active | home
		// action -> key sequences; an empty list disables the action
		std::map<QString, QStringList> keybinds = defaultKeybinds();

		bool operator==(const Values&) const = default;
	};

	explicit ConsoleSettings(QObject* parent = nullptr);

	[[nodiscard]] static std::map<QString, QStringList> defaultKeybinds();

	[[nodiscard]] static QString defaultPath();
	// Parses a settings document. Returns false (and leaves `out` untouched) on invalid JSON,
	// with `error` describing where. Comments (// and /* */) and trailing commas are allowed.
	[[nodiscard]] static bool parse(const QByteArray& json, Values& out, QString* error = nullptr);
	// Blanks comments and trailing commas with spaces, so error offsets stay valid.
	[[nodiscard]] static QByteArray stripJsonc(const QByteArray& json);

	void load(const QString& path);

	[[nodiscard]] QString configPath() const { return this->mPath; }
	[[nodiscard]] QString fontFamily() const { return this->mValues.fontFamily; }
	[[nodiscard]] qreal fontSize() const { return this->mValues.fontSize; }
	[[nodiscard]] QString cursorStyle() const { return this->mValues.cursorStyle; }
	[[nodiscard]] bool cursorBlink() const { return this->mValues.cursorBlink; }
	[[nodiscard]] int scrollbackLines() const { return this->mValues.scrollbackLines; }
	[[nodiscard]] int paddingX() const { return this->mValues.paddingX; }
	[[nodiscard]] int paddingY() const { return this->mValues.paddingY; }
	[[nodiscard]] QString command() const { return this->mValues.command; }
	[[nodiscard]] QString workingDirectory() const { return this->mValues.workingDirectory; }
	[[nodiscard]] QString tabBar() const { return this->mValues.tabBar; }
	[[nodiscard]] QString newTabDirectory() const { return this->mValues.newTabDirectory; }
	[[nodiscard]] QVariantMap keybinds() const;

signals:
	void changed();

private:
	void reload();
	void rewatch();

	QString mPath;
	Values mValues;
	QFileSystemWatcher mWatcher;
	QTimer mDebounce;
	bool mWarnedInvalid = false;
};
