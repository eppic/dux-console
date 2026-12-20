#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

// What the command line asks for.
//
//   starch-console [--working-directory DIR] [--title TEXT] [--new-tab] [-e COMMAND [ARGS...]]
//   starch-console ctl ACTION [ARGS...] [--window PID] [...]
//
// Everything after -e belongs to the command. Options this app does not know are handed to the
// runtime when a window starts, and refused for ctl.
struct LaunchOptions {
	enum class Mode {
		Window,  // start a window of its own
		NewTab,  // a tab in the running window, else a window
		Control, // ctl: talk to the running window and print its answer
		Help,
	};

	Mode mode = Mode::Window;
	QStringList command;
	QString workingDirectory;
	QString title;
	QString action;
	QStringList actionArgs;
	qint64 window = 0;
	bool force = false;
	QStringList runtimeArgs;
	QString error;

	// args come without the program name. Relative directories resolve against `cwd`.
	static LaunchOptions parse(const QStringList& args, const QString& cwd);
	static QString usage();

	// The message for a running window: {"action": ..., ...}.
	[[nodiscard]] QJsonObject request() const;
};
