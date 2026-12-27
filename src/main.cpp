#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <cstdio>

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtQml/qqml.h>
#include <dux-qt-runtime/dux_qt_runtime.h>

#include "bell.hpp"
#include "closeguard.hpp"
#include "compositor.hpp"
#include "consolesettings.hpp"
#include "launchoptions.hpp"
#include "remotecontrol.hpp"
#include "systemtheme.hpp"
#include "terminalitem.hpp"

namespace {

// Hands a request to the running window. Prints ctl answers; returns the exit code, or -1
// when no window answered.
int forward(const LaunchOptions& options, bool print) {
	auto request = options.request();
	const auto token = qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
	if (!token.isEmpty()) request.insert("token", token);
	QString error;
	const auto answer = RemoteControl::send(request, options.window, &error);
	if (answer.isEmpty()) {
		if (print) std::fprintf(stderr, "starch-console: %s\n", qPrintable(error));
		return -1;
	}
	const auto reply = QJsonDocument::fromJson(answer).object();
	const bool ok = reply.value("ok").toBool();
	if (print) std::printf("%s\n", answer.constData());
	else if (!ok) std::fprintf(stderr, "starch-console: %s\n", qPrintable(reply.value("error").toString()));
	return ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
	QStringList rawArgs;
	for (int i = 1; i < argc; i++) rawArgs.append(QString::fromLocal8Bit(argv[i]));
	const auto options = LaunchOptions::parse(rawArgs, QDir::currentPath());
	if (!options.error.isEmpty()) {
		std::fprintf(stderr, "starch-console: %s\n\n%s", qPrintable(options.error), qPrintable(LaunchOptions::usage()));
		return 2;
	}
	switch (options.mode) {
	case LaunchOptions::Mode::Help: std::printf("%s", qPrintable(LaunchOptions::usage())); return 0;
	case LaunchOptions::Mode::Control: {
		const int code = forward(options, true);
		return code < 0 ? 1 : code;
	}
	case LaunchOptions::Mode::NewTab: {
		const int code = forward(options, false);
		if (code >= 0) return code;
		if (options.window > 0) return 1; // that window is gone; do not open another one
		break; // nothing runs yet: this becomes the window
	}
	case LaunchOptions::Mode::Window: break;
	}
	RemoteControl::setStartup(options.command, options.workingDirectory, options.title);

	// Types are registered process-wide, before the runtime creates its engine.
	qmlRegisterType<ConsoleSettings>("Starch.Console", 1, 0, "ConsoleSettings");
	qmlRegisterType<TerminalItem>("Starch.Console", 1, 0, "TerminalView");
	qmlRegisterSingletonType<RemoteControl>("Starch.Console", 1, 0, "RemoteControl", [](QQmlEngine*, QJSEngine*) -> QObject* {
		return new RemoteControl();
	});
	qmlRegisterSingletonType<CloseGuard>("Starch.Console", 1, 0, "CloseGuard", [](QQmlEngine*, QJSEngine*) -> QObject* {
		return new CloseGuard();
	});
	qmlRegisterSingletonType<Bell>("Starch.Console", 1, 0, "Bell", [](QQmlEngine*, QJSEngine*) -> QObject* {
		return new Bell();
	});
	qmlRegisterSingletonType<Compositor>("Starch.Console", 1, 0, "Compositor", [](QQmlEngine*, QJSEngine*) -> QObject* {
		return new Compositor();
	});
	qmlRegisterSingletonType<SystemTheme>("Starch.Console", 1, 0, "SystemTheme", [](QQmlEngine*, QJSEngine*) -> QObject* {
		return new SystemTheme();
	});

	// QML UI directory: $STARCH_CONSOLE_SHELL, then the installed copy next to the binary
	// (<prefix>/share/starch-console/quickshell), then the source tree this was built from.
	std::string shellDir;
	if (const char* env = std::getenv("STARCH_CONSOLE_SHELL"); env && *env) {
		shellDir = env;
	} else {
		std::error_code ec;
		const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
		const auto installed = exe.parent_path().parent_path() / "share" / "starch-console" / "quickshell";
		if (!ec && std::filesystem::exists(installed / "shell.qml")) shellDir = installed.string();
		else shellDir = STARCH_CONSOLE_SHELL_DIR;
	}
	const char* shell = shellDir.c_str();

	// starch-console [extra runtime args] -> <argv0> -p <shell> [extra runtime args]
	std::vector<std::string> args {argv[0], "-p", shell};
	for (const auto& a: options.runtimeArgs) args.emplace_back(a.toLocal8Bit().toStdString());

	std::vector<char*> cargs;
	for (auto& a: args) cargs.push_back(a.data());
	cargs.push_back(nullptr);

	return dqr_main(static_cast<int>(args.size()), cargs.data());
}
