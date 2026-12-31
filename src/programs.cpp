#include "programs.hpp"

#include <algorithm>

#include <QHash>

namespace {

const QHash<QString, QString>& kinds() {
	static const QHash<QString, QString> found = [] {
		QHash<QString, QString> h;
		const auto add = [&h](const char* kind, std::initializer_list<const char*> names) {
			for (const auto* name: names) h.insert(QString::fromLatin1(name), QString::fromLatin1(kind));
		};
		// Only the well-known ones.
		add("chatbot", {"claude", "codex", "gemini", "agy", "copilot", "cursor-agent", "opencode", "aider", "crush", "amp", "qwen"});
		add("editor", {"vi", "vim", "nvim", "vimdiff", "view", "nano", "pico", "micro", "hx", "helix", "kak", "emacs", "emacsclient",
		    "joe", "ne", "mcedit"});
		add("remote", {"ssh", "autossh", "mosh", "mosh-client"});
		add("monitor", {"top", "htop", "btop", "bpytop", "bashtop", "btm", "atop", "glances", "nvtop", "radeontop", "amdgpu_top",
		    "intel_gpu_top", "iotop", "iftop", "nethogs", "powertop", "gotop", "zenith", "s-tui"});
		add("files", {"yazi", "ranger", "nnn", "lf", "mc", "vifm", "broot", "joshuto", "xplr", "spf", "superfile", "fff"});
		return h;
	}();
	return found;
}

QString baseName(const QString& path) {
	auto name = path.section('/', -1);
	// NixOS starts programs through a wrapper: .htop-wrapped
	if (name.startsWith('.')) name.remove(0, 1);
	if (name.endsWith(QLatin1String("-wrapped"))) name.chop(8);
	return name;
}

bool isInterpreter(const QString& name) {
	return name == QLatin1String("node") || name == QLatin1String("bun") || name == QLatin1String("deno")
	    || name.startsWith(QLatin1String("python"));
}

} // namespace

namespace programs {

QStringList namesOf(const QString& processName, const QByteArray& cmdline) {
	QStringList names {baseName(processName)};
	const auto args = QString::fromLocal8Bit(cmdline).split(QChar('\0'));
	const auto called = baseName(args.value(0));
	if (!called.isEmpty() && !names.contains(called)) names.append(called);
	// Node names its main thread itself, so only what it was called by tells. Cursor's agent is node
	// under the name of its link, which is just "agent" by now.
	if (args.value(1).contains(QLatin1String("/cursor-agent/")) || args.value(2).contains(QLatin1String("/cursor-agent/"))) {
		names.append(QStringLiteral("cursor-agent"));
	}
	if (!isInterpreter(called)) return names;
	for (qsizetype i = 1; i < args.size(); i++) {
		if (args[i].isEmpty() || args[i] == QLatin1String("-c") || args[i] == QLatin1String("-e")) break;
		if (args[i].startsWith('-')) continue; // for "-m" the module follows
		auto script = baseName(args[i]);
		for (const char* suffix: {".js", ".mjs", ".cjs", ".py"}) {
			if (script.endsWith(QLatin1String(suffix))) script.truncate(script.lastIndexOf('.'));
		}
		names.append(script);
		break;
	}
	return names;
}

QString kindOf(const QList<QStringList>& processes) {
	QString newest;
	for (qsizetype i = 0; i < processes.size(); i++) {
		for (const auto& name: processes[i]) {
			const auto kind = kinds().value(name);
			if (kind.isEmpty()) continue;
			// It runs other programs all the time.
			if (kind == QLatin1String("chatbot")) return kind;
			// git and rsync use ssh too.
			if (kind == QLatin1String("remote") && i > 0) continue;
			newest = kind;
			break;
		}
	}
	return newest;
}

} // namespace programs
