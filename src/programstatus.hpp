#pragma once

#include <QHash>
#include <QString>
#include <ghostty/vt.h>

// What the programs in one terminal say they are doing (OSC 7501): one record per id, kept by the
// rules of the Program Status Protocol. Not thread-safe.
class ProgramStatus {
public:
	struct Report {
		GhosttyProgramStatusState state = GHOSTTY_PROGRAM_STATUS_STATE_IDLE;
		GhosttyProgramStatusKind kind = GHOSTTY_PROGRAM_STATUS_KIND_NONE;
		int progress = -1;
		QString id; // empty for the program itself, "build/test" is a child of "build"
		QString title;
		QString message;

		bool operator==(const Report&) const = default;
	};

	// The records in short.
	struct Summary {
		// The newest record that wants the user to look: "blocked", "done" or "error", else empty.
		QString attention;
		QString kind; // of "blocked": "permission", "question", "auth" or empty
		QString text;
		quint64 serial = 0;  // another one for each new reason to look
		bool fresh = false;  // reported since the last shell prompt, and with a text
		bool working = false;
		int progress = -1; // of the work, -1 if it is not known

		bool operator==(const Summary&) const = default;
	};

	void apply(const Report& report);
	// A shell prompt began or the program ended: nobody works or waits any more, results stay.
	void programsGone();
	[[nodiscard]] Summary summary() const;
	[[nodiscard]] qsizetype count() const { return this->mRecords.size(); }

private:
	struct Record {
		Report report;
		quint64 updated = 0;
		quint64 changed = 0; // the same report again does not count
	};

	QHash<QString, Record> mRecords;
	quint64 mSerial = 0;
	quint64 mGoneSerial = 0;
};
