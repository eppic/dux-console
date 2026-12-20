#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <QtQml/qqml.h>
#include <dux-qt-runtime/dux_qt_runtime.h>

#include "closeguard.hpp"
#include "consolesettings.hpp"
#include "terminalitem.hpp"

int main(int argc, char** argv) {
	// Types are registered process-wide, before the runtime creates its engine.
	qmlRegisterType<ConsoleSettings>("Starch.Console", 1, 0, "ConsoleSettings");
	qmlRegisterType<TerminalItem>("Starch.Console", 1, 0, "TerminalView");
	qmlRegisterSingletonType<CloseGuard>("Starch.Console", 1, 0, "CloseGuard", [](QQmlEngine*, QJSEngine*) -> QObject* {
		return new CloseGuard();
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
	for (int i = 1; i < argc; i++) args.emplace_back(argv[i]);

	std::vector<char*> cargs;
	for (auto& a: args) cargs.push_back(a.data());
	cargs.push_back(nullptr);

	return dqr_main(static_cast<int>(args.size()), cargs.data());
}
