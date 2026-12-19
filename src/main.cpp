#include <cstdlib>
#include <string>
#include <vector>

#include <dux-qt-runtime/dux_qt_runtime.h>


int main(int argc, char** argv) {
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