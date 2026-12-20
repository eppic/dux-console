#include "launchoptions.hpp"

#include <QDir>
#include <QJsonArray>

namespace {

const QStringList actions = {"new-tab", "list-tabs", "focus-tab", "close-tab", "rename-tab"};

// --name VALUE or --name=VALUE; advances i past the value.
bool takeValue(const QStringList& args, qsizetype& i, const QString& name, QString* value, QString* error) {
	const auto& arg = args.at(i);
	if (arg.startsWith(name + '=')) {
		*value = arg.mid(name.size() + 1);
		return true;
	}
	if (arg != name) return false;
	if (i + 1 >= args.size()) {
		*error = QStringLiteral("%1 needs a value").arg(name);
		return true;
	}
	*value = args.at(++i);
	return true;
}

} // namespace

LaunchOptions LaunchOptions::parse(const QStringList& args, const QString& cwd) {
	LaunchOptions o;
	qsizetype i = 0;
	if (!args.isEmpty() && args.first() == QLatin1String("ctl")) {
		o.mode = Mode::Control;
		i = 1;
	}

	QStringList positional;
	QString directory;
	QString windowText;
	for (; i < args.size() && o.error.isEmpty(); i++) {
		const auto& arg = args.at(i);
		if (arg == QLatin1String("-e")) {
			o.command = args.mid(i + 1);
			if (o.command.isEmpty()) o.error = QStringLiteral("-e needs a command");
			break;
		}
		if (arg == QLatin1String("-h") || arg == QLatin1String("--help")) {
			o.mode = Mode::Help;
			return o;
		}
		if (takeValue(args, i, QStringLiteral("--working-directory"), &directory, &o.error)) continue;
		if (takeValue(args, i, QStringLiteral("--title"), &o.title, &o.error)) continue;
		if (takeValue(args, i, QStringLiteral("--window"), &windowText, &o.error)) {
			bool ok = false;
			o.window = windowText.toLongLong(&ok);
			if (o.error.isEmpty() && (!ok || o.window <= 0)) o.error = QStringLiteral("--window needs a process id");
			continue;
		}
		if (arg == QLatin1String("--new-tab")) {
			if (o.mode == Mode::Window) o.mode = Mode::NewTab;
			continue;
		}
		if (arg == QLatin1String("--force")) {
			o.force = true;
			continue;
		}
		if (o.mode == Mode::Control) {
			if (arg.startsWith('-') && arg.size() > 1) o.error = QStringLiteral("unknown option %1").arg(arg);
			else positional.append(arg);
		} else {
			o.runtimeArgs.append(arg);
		}
	}
	if (!o.error.isEmpty()) return o;

	if (!directory.isEmpty()) o.workingDirectory = QDir(cwd).absoluteFilePath(directory);

	if (o.mode == Mode::Control) {
		if (positional.isEmpty()) {
			o.error = QStringLiteral("ctl needs an action: %1").arg(actions.join(", "));
			return o;
		}
		o.action = positional.takeFirst();
		o.actionArgs = positional;
		if (!actions.contains(o.action)) {
			o.error = QStringLiteral("unknown action %1").arg(o.action);
		} else if (o.action == QLatin1String("new-tab") || o.action == QLatin1String("list-tabs")) {
			if (!o.actionArgs.isEmpty()) o.error = QStringLiteral("%1 takes no arguments").arg(o.action);
		} else {
			const qsizetype most = o.action == QLatin1String("rename-tab") ? 2 : 1;
			bool ok = false;
			if (!o.actionArgs.isEmpty()) o.actionArgs.first().toInt(&ok);
			if (o.actionArgs.isEmpty() || o.actionArgs.size() > most || !ok) {
				o.error = o.action == QLatin1String("rename-tab") ? QStringLiteral("usage: ctl rename-tab ID [TITLE]")
				                                                  : QStringLiteral("usage: ctl %1 ID").arg(o.action);
			}
		}
	} else if (o.mode == Mode::NewTab) {
		o.action = QStringLiteral("new-tab");
	}
	return o;
}

QJsonObject LaunchOptions::request() const {
	QJsonObject r {{"action", this->action}};
	if (!this->command.isEmpty()) r.insert("command", QJsonArray::fromStringList(this->command));
	if (!this->workingDirectory.isEmpty()) r.insert("cwd", this->workingDirectory);
	if (!this->title.isEmpty()) r.insert("title", this->title);
	if (this->force) r.insert("force", true);
	if (!this->actionArgs.isEmpty()) r.insert("tab", this->actionArgs.first().toInt());
	if (this->action == QLatin1String("rename-tab")) r.insert("title", this->actionArgs.value(1));
	return r;
}

QString LaunchOptions::usage() {
	return QStringLiteral(
	    "Usage:\n"
	    "  starch-console [OPTIONS] [-e COMMAND [ARGS...]]\n"
	    "  starch-console ctl ACTION [ARGS...] [--window PID]\n"
	    "\n"
	    "Options:\n"
	    "  -e COMMAND [ARGS...]       Run COMMAND instead of the shell; everything after -e belongs to it\n"
	    "  --working-directory DIR    Start in DIR\n"
	    "  --title TEXT               Fixed tab title\n"
	    "  --new-tab                  Open a tab in the running window instead of a new window\n"
	    "  --window PID               Talk to the window of process PID (default: the last focused one)\n"
	    "  -h, --help                 Show this help\n"
	    "\n"
	    "Actions (answers are JSON on stdout):\n"
	    "  new-tab [--working-directory DIR] [--title TEXT] [-e COMMAND...]   Prints the new tab's id\n"
	    "  list-tabs                                                         Tabs with id, title, directory, running commands\n"
	    "  focus-tab ID\n"
	    "  close-tab ID [--force]     Asks first like the close button, unless --force\n"
	    "  rename-tab ID [TITLE]      Without TITLE the shell's title comes back\n");
}
