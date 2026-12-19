#include <cstdlib>
#include <string>
#include <vector>

#include <QtQml/qqml.h>
#include <dux-qt-runtime/dux_qt_runtime.h>

#include "consolesettings.hpp"
#include "terminalitem.hpp"

int main(int argc, char** argv) {
	// Types are registered process-wide, before the runtime creates its engine.
	qmlRegisterType<ConsoleSettings>("Starch.Console", 1, 0, "ConsoleSettings");
	qmlRegisterType<TerminalItem>("Starch.Console", 1, 0, "TerminalView");

	const char* shell = std::getenv("STARCH_CONSOLE_SHELL");
	if (!shell || !*shell) shell = STARCH_CONSOLE_SHELL_DIR;

	// starch-console [extra runtime args] -> <argv0> -p <shell> [extra runtime args]
	std::vector<std::string> args {argv[0], "-p", shell};
	for (int i = 1; i < argc; i++) args.emplace_back(argv[i]);

	std::vector<char*> cargs;
	for (auto& a: args) cargs.push_back(a.data());
	cargs.push_back(nullptr);

	return dqr_main(static_cast<int>(args.size()), cargs.data());
}
