#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <map>
#include <optional>
#include <QTimer>

// The app's settings, read from ~/.config/dux/console/settings.json and
// reloaded when the file changes. Every key is optional; a missing or invalid
// value keeps its default. Empty strings mean "not set", so QML can fall back
// (for example to the DMS monospace font).
class ConsoleSettings: public QObject {
	Q_OBJECT
	Q_PROPERTY(QString configPath READ configPath CONSTANT)
	Q_PROPERTY(QString theme READ theme NOTIFY changed)
	Q_PROPERTY(QString colorSource READ colorSource NOTIFY changed)
	Q_PROPERTY(QString preset READ preset NOTIFY changed)
	Q_PROPERTY(bool alwaysBlack READ alwaysBlack NOTIFY changed)
	Q_PROPERTY(QString minimumContrast READ minimumContrast NOTIFY changed)
	Q_PROPERTY(int opacity READ opacity NOTIFY changed)
	Q_PROPERTY(bool backgroundBlur READ backgroundBlur NOTIFY changed)
	Q_PROPERTY(QString motionDuration READ motionDuration NOTIFY changed)
	Q_PROPERTY(bool reduceMotion READ reduceMotion NOTIFY changed)
	Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY changed)
	Q_PROPERTY(qreal fontSize READ fontSize NOTIFY changed)
	Q_PROPERTY(QString cursorStyle READ cursorStyle NOTIFY changed)
	Q_PROPERTY(bool cursorBlink READ cursorBlink NOTIFY changed)
	Q_PROPERTY(int scrollbackLines READ scrollbackLines NOTIFY changed)
	Q_PROPERTY(int scrollbackMemory READ scrollbackMemory NOTIFY changed)
	Q_PROPERTY(int imageMemory READ imageMemory NOTIFY changed)
	Q_PROPERTY(int paddingX READ paddingX NOTIFY changed)
	Q_PROPERTY(int paddingY READ paddingY NOTIFY changed)
	Q_PROPERTY(QString command READ command NOTIFY changed)
	Q_PROPERTY(bool shellIntegration READ shellIntegration NOTIFY changed)
	Q_PROPERTY(QString workingDirectory READ workingDirectory NOTIFY changed)
	Q_PROPERTY(QString tabBar READ tabBar NOTIFY changed)
	Q_PROPERTY(QString newTabButton READ newTabButton NOTIFY changed)
	Q_PROPERTY(QString newTabDirectory READ newTabDirectory NOTIFY changed)
	Q_PROPERTY(QString newWindowDirectory READ newWindowDirectory NOTIFY changed)
	Q_PROPERTY(QString scrollbar READ scrollbar NOTIFY changed)
	Q_PROPERTY(QString minimap READ minimap NOTIFY changed)
	Q_PROPERTY(QString confirmClose READ confirmClose NOTIFY changed)
	Q_PROPERTY(QString keepTabOpen READ keepTabOpen NOTIFY changed)
	Q_PROPERTY(QString findBarPosition READ findBarPosition NOTIFY changed)
	Q_PROPERTY(QString allAction READ allAction NOTIFY changed)
	Q_PROPERTY(QString linkClick READ linkClick NOTIFY changed)
	Q_PROPERTY(QString middleClick READ middleClick NOTIFY changed)
	Q_PROPERTY(QString mouseShiftCapture READ mouseShiftCapture NOTIFY changed)
	Q_PROPERTY(QString programClipboard READ programClipboard NOTIFY changed)
	Q_PROPERTY(QString zoomScope READ zoomScope NOTIFY changed)
	Q_PROPERTY(bool zoomWheel READ zoomWheel NOTIFY changed)
	Q_PROPERTY(bool zoomHint READ zoomHint NOTIFY changed)
	Q_PROPERTY(QString bell READ bell NOTIFY changed)
	Q_PROPERTY(bool programNotify READ programNotify NOTIFY changed)
	Q_PROPERTY(bool progressBar READ progressBar NOTIFY changed)
	Q_PROPERTY(bool drawBoxCharacters READ drawBoxCharacters NOTIFY changed)
	Q_PROPERTY(bool ligatures READ ligatures NOTIFY changed)
	Q_PROPERTY(bool passwordLock READ passwordLock NOTIFY changed)
	Q_PROPERTY(bool passwordNotify READ passwordNotify NOTIFY changed)
	Q_PROPERTY(bool pasteProtection READ pasteProtection NOTIFY changed)
	Q_PROPERTY(bool commandNotify READ commandNotify NOTIFY changed)
	Q_PROPERTY(int commandNotifyAfter READ commandNotifyAfter NOTIFY changed)
	Q_PROPERTY(bool copyHint READ copyHint NOTIFY changed)
	Q_PROPERTY(bool linkUnderlineAll READ linkUnderlineAll NOTIFY changed)
	Q_PROPERTY(QString newTabPosition READ newTabPosition NOTIFY changed)
	Q_PROPERTY(QString tabSwitch READ tabSwitch NOTIFY changed)
	Q_PROPERTY(bool folderIcons READ folderIcons NOTIFY changed)
	Q_PROPERTY(bool programIcons READ programIcons NOTIFY changed)
	Q_PROPERTY(QVariantMap keybinds READ keybinds NOTIFY changed)
	Q_PROPERTY(QVariantMap defaultKeys READ defaultKeys CONSTANT)
	// What is wrong with the file, one line each; empty when nothing is. Re-sent on every reload
	// that finds problems, also the same ones.
	// All settings but the keybinds, as key -> value: what applies now, and the defaults.
	Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
	Q_PROPERTY(QVariantMap defaults READ defaults CONSTANT)
	// Why the file cannot be read at all (a mistake in its JSON), empty if it can. Nothing is
	// written to it then.
	Q_PROPERTY(QString fileError READ fileError NOTIFY problemsChanged)
	// Why the last change could not be saved, empty if it was.
	Q_PROPERTY(QString writeError READ writeError NOTIFY writeErrorChanged)
	Q_PROPERTY(QStringList problems READ problems NOTIFY problemsChanged)

public:
	struct Values {
		QString theme = QStringLiteral("auto"); // auto | light | dark
		QString colorSource = QStringLiteral("auto"); // auto | preset: auto takes the colors DMS generates
		QString preset = QStringLiteral("purple"); // the palette for colorSource "preset" (StockTheme.js of the Dux library)
		bool alwaysBlack = false; // pure black behind the terminal in the dark theme
		QString minimumContrast = "off"; // themes in which text colors that are hard to read are changed: off, light, dark, both
		int opacity = 100; // of the window background in percent; text and colored cells stay solid
		bool backgroundBlur = false; // blurs what shows through, if the compositor can
		QString motionDuration = QStringLiteral("medium"); // off | shorter | short | medium | long | longer
		bool reduceMotion = false; // no moving and growing, only fading
		QString fontFamily;
		qreal fontSize = 12;
		QString cursorStyle = QStringLiteral("block");
		bool cursorBlink = true;
		int scrollbackLines = 10000;
		int scrollbackMemory = 200; // MB per terminal, 0 = no limit; the first limit reached counts
		int imageMemory = 320; // MB for images per terminal and screen (normal, full-screen), 0 = no images
		int paddingX = 6;
		int paddingY = 6;
		QString command;
		QString workingDirectory;
		bool shellIntegration = true; // bash and zsh mark their prompts and output for the terminal
		QString tabBar = QStringLiteral("multiple"); // multiple | always
		QString newTabButton = QStringLiteral("left"); // left | right | off: where it is while there is no tab bar; off hides the tab bar's too
		QString newTabDirectory = QStringLiteral("active"); // active | home
		QString newWindowDirectory = QStringLiteral("active"); // active | home
		QString scrollbar = QStringLiteral("auto"); // auto | always | never
		QString minimap = QStringLiteral("search"); // always | search | never
		QString confirmClose = QStringLiteral("running"); // never | running | always
		QString keepTabOpen = QStringLiteral("error"); // error | always | never: when a tab stays after its program ended
		// topLeft | topCenter | topRight | bottomLeft | bottomCenter | bottomRight
		QString findBarPosition = QStringLiteral("topRight");
		QString allAction = QStringLiteral("selectAndCopy"); // selectAndCopy | select: what "all" in the menu and its key do
		QString linkClick = QStringLiteral("ctrl"); // ctrl | click | off: how a link is opened
		QString middleClick = QStringLiteral("paste"); // paste | scroll: paste the selection or scroll as in a browser
		QString mouseShiftCapture = QStringLiteral("app"); // app | never: whether an app may ask for the mouse with Shift held
		QString programClipboard = QStringLiteral("write"); // write | readWrite | off: what programs may do with the clipboard (OSC 52)
		QString zoomScope = QStringLiteral("tab"); // tab | window | all: what zooming changes; it starts at fontSize
		bool zoomWheel = true; // Ctrl+wheel zooms
		bool zoomHint = true;  // the zoom level shows for a moment after it changed
		QString bell = QStringLiteral("visual"); // visual | sound | both | off: visual marks the tab and the window
		bool programNotify = true;  // notifications that programs ask for (OSC 9, OSC 777)
		bool progressBar = true;    // the progress programs report (OSC 9;4), in the terminal or its tab
		bool drawBoxCharacters = true; // lines, blocks and Braille drawn by us, not the font
		bool ligatures = true;      // joined characters such as -> and !=, if the font has them
		bool passwordLock = true;   // a lock in place of the cursor while a program asks for a password
		bool passwordNotify = true; // a notification when that happens in a tab nobody looks at
		bool pasteProtection = true; // ask before pasting text that could run commands on its own
		bool commandNotify = true;  // a notification when a command nobody looks at ends
		int commandNotifyAfter = 5; // only if it took this many seconds
		bool copyHint = true;  // "Copied to clipboard" shows for a moment after copying
		bool linkUnderlineAll = true; // every link on screen is underlined while the link keys are held
		QString newTabPosition = QStringLiteral("next"); // next | end: where a new tab goes
		QString tabSwitch = QStringLiteral("order"); // order | recent: what Ctrl+Tab steps through
		bool folderIcons = true; // the icon of a tab shows what kind of folder it is in
		bool programIcons = true; // ... or what kind of program runs in it
		// action -> key sequences; empty when "none" turned the action off
		std::map<QString, QStringList> keybinds = defaultKeybinds();

		bool operator==(const Values&) const = default;
	};

	explicit ConsoleSettings(QObject* parent = nullptr);

	[[nodiscard]] static std::map<QString, QStringList> defaultKeybinds();

	[[nodiscard]] static QString defaultPath();
	// Parses a settings document. Returns false (and leaves `out` untouched) on invalid JSON,
	// with `error` describing where. Values that cannot be used keep their default and are listed
	// in `problems`.
	[[nodiscard]] static bool parse(const QByteArray& json, Values& out, QString* error = nullptr, QStringList* problems = nullptr);

	void load(const QString& path);

	[[nodiscard]] QString configPath() const { return this->mPath; }
	[[nodiscard]] QString theme() const { return this->mValues.theme; }
	[[nodiscard]] QString colorSource() const { return this->mValues.colorSource; }
	[[nodiscard]] QString preset() const { return this->mValues.preset; }
	[[nodiscard]] bool alwaysBlack() const { return this->mValues.alwaysBlack; }
	[[nodiscard]] QString minimumContrast() const { return this->mValues.minimumContrast; }
	[[nodiscard]] int opacity() const { return this->mValues.opacity; }
	[[nodiscard]] bool backgroundBlur() const { return this->mValues.backgroundBlur; }
	[[nodiscard]] QString motionDuration() const { return this->mValues.motionDuration; }
	[[nodiscard]] bool reduceMotion() const { return this->mValues.reduceMotion; }
	[[nodiscard]] QString fontFamily() const { return this->mValues.fontFamily; }
	[[nodiscard]] qreal fontSize() const { return this->mValues.fontSize; }
	[[nodiscard]] QString cursorStyle() const { return this->mValues.cursorStyle; }
	[[nodiscard]] bool cursorBlink() const { return this->mValues.cursorBlink; }
	[[nodiscard]] int scrollbackLines() const { return this->mValues.scrollbackLines; }
	[[nodiscard]] int scrollbackMemory() const { return this->mValues.scrollbackMemory; }
	[[nodiscard]] int imageMemory() const { return this->mValues.imageMemory; }
	[[nodiscard]] int paddingX() const { return this->mValues.paddingX; }
	[[nodiscard]] int paddingY() const { return this->mValues.paddingY; }
	[[nodiscard]] QString command() const { return this->mValues.command; }
	[[nodiscard]] QString workingDirectory() const { return this->mValues.workingDirectory; }
	[[nodiscard]] QString tabBar() const { return this->mValues.tabBar; }
	[[nodiscard]] QString scrollbar() const { return this->mValues.scrollbar; }
	[[nodiscard]] QString minimap() const { return this->mValues.minimap; }
	[[nodiscard]] QString confirmClose() const { return this->mValues.confirmClose; }
	[[nodiscard]] bool shellIntegration() const { return this->mValues.shellIntegration; }
	[[nodiscard]] QString keepTabOpen() const { return this->mValues.keepTabOpen; }
	[[nodiscard]] QString findBarPosition() const { return this->mValues.findBarPosition; }
	[[nodiscard]] QString allAction() const { return this->mValues.allAction; }
	[[nodiscard]] QString linkClick() const { return this->mValues.linkClick; }
	[[nodiscard]] QString middleClick() const { return this->mValues.middleClick; }
	[[nodiscard]] QString mouseShiftCapture() const { return this->mValues.mouseShiftCapture; }
	[[nodiscard]] QString programClipboard() const { return this->mValues.programClipboard; }
	[[nodiscard]] QString zoomScope() const { return this->mValues.zoomScope; }
	[[nodiscard]] bool zoomWheel() const { return this->mValues.zoomWheel; }
	[[nodiscard]] bool zoomHint() const { return this->mValues.zoomHint; }
	[[nodiscard]] QString bell() const { return this->mValues.bell; }
	[[nodiscard]] bool programNotify() const { return this->mValues.programNotify; }
	[[nodiscard]] bool progressBar() const { return this->mValues.progressBar; }
	[[nodiscard]] bool drawBoxCharacters() const { return this->mValues.drawBoxCharacters; }
	[[nodiscard]] bool ligatures() const { return this->mValues.ligatures; }
	[[nodiscard]] bool passwordLock() const { return this->mValues.passwordLock; }
	[[nodiscard]] bool passwordNotify() const { return this->mValues.passwordNotify; }
	[[nodiscard]] bool pasteProtection() const { return this->mValues.pasteProtection; }
	[[nodiscard]] bool commandNotify() const { return this->mValues.commandNotify; }
	[[nodiscard]] int commandNotifyAfter() const { return this->mValues.commandNotifyAfter; }
	[[nodiscard]] bool copyHint() const { return this->mValues.copyHint; }
	[[nodiscard]] bool linkUnderlineAll() const { return this->mValues.linkUnderlineAll; }
	[[nodiscard]] QString newTabPosition() const { return this->mValues.newTabPosition; }
	[[nodiscard]] QString tabSwitch() const { return this->mValues.tabSwitch; }
	[[nodiscard]] bool folderIcons() const { return this->mValues.folderIcons; }
	[[nodiscard]] bool programIcons() const { return this->mValues.programIcons; }
	[[nodiscard]] QString newTabButton() const { return this->mValues.newTabButton; }
	[[nodiscard]] QString newTabDirectory() const { return this->mValues.newTabDirectory; }
	[[nodiscard]] QString newWindowDirectory() const { return this->mValues.newWindowDirectory; }
	[[nodiscard]] QVariantMap keybinds() const;
	[[nodiscard]] QVariantMap defaultKeys() const;
	[[nodiscard]] QVariantMap values() const { return toMap(this->mValues); }
	[[nodiscard]] QVariantMap defaults() const { return toMap({}); }
	[[nodiscard]] QString fileError() const { return this->mFileError; }
	[[nodiscard]] QString writeError() const { return this->mWriteError; }

	// Writes one setting to the file, which keeps its order and formatting. False if the value is
	// not allowed or the file cannot be written.
	Q_INVOKABLE bool set(const QString& key, const QVariant& value);
	// Writes the keys of one or more actions at once; an empty list turns an action off.
	Q_INVOKABLE bool setKeybinds(const QVariantMap& keys);
	// A pressed key as it is written in the file ("Ctrl+Shift+T"); empty for a modifier alone.
	Q_INVOKABLE [[nodiscard]] static QString keyText(int key, int modifiers);
	// Whether a shortcut with this key would get in the way of typing ("A", "Shift+Tab", "Up").
	Q_INVOKABLE [[nodiscard]] static bool isTypingKey(int key, int modifiers);
	// Writes the default of every setting that is in the file, the keybinds included.
	Q_INVOKABLE bool resetAll();
	// Opens the file with the desktop's program for it; creates it if there is none.
	Q_INVOKABLE bool openFile();
	// The installed font families whose characters all have the same width.
	Q_INVOKABLE [[nodiscard]] QStringList monospaceFonts() const;

	[[nodiscard]] QStringList problems() const { return this->mProblems; }

signals:
	void changed();
	void problemsChanged();
	void writeErrorChanged();

private:
	[[nodiscard]] static QVariantMap toMap(const Values& values);
	[[nodiscard]] static QJsonValue keysToJson(const QStringList& keys);
	// The file's text, "{}" for an empty or missing one; nothing (and writeError) if it cannot be used.
	[[nodiscard]] std::optional<QByteArray> readForChange();
	bool save(const QByteArray& json);
	bool fail(const QString& why);
	void reload();
	void rewatch();

	QString mPath;
	Values mValues;
	QFileSystemWatcher mWatcher;
	QTimer mDebounce;
	QStringList mProblems;
	QString mFileError;
	QString mWriteError;
};
