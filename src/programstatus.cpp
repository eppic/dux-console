#include "programstatus.hpp"

#include <algorithm>

namespace {
constexpr qsizetype MaxRecords = 256; // the protocol's limit
}

void ProgramStatus::apply(const Report& report) {
	if (report.state == GHOSTTY_PROGRAM_STATUS_STATE_CLEAR) {
		if (report.id.isEmpty()) {
			this->mRecords.clear();
			return;
		}
		this->mRecords.removeIf([&](const auto& it) { return it.key() == report.id || it.key().startsWith(report.id + '/'); });
		return;
	}
	if (!this->mRecords.contains(report.id) && this->mRecords.size() >= MaxRecords) {
		const auto oldest = std::min_element(this->mRecords.cbegin(), this->mRecords.cend(), [](const Record& a, const Record& b) { return a.updated < b.updated; });
		this->mRecords.erase(oldest);
	}
	auto& record = this->mRecords[report.id];
	record.updated = ++this->mSerial;
	// Progress alone is no news.
	const auto& old = record.report;
	if (!record.changed || old.state != report.state || old.kind != report.kind || old.title != report.title || old.message != report.message) {
		record.changed = record.updated;
	}
	record.report = report;
}

void ProgramStatus::programsGone() {
	this->mGoneSerial = this->mSerial;
	this->mRecords.removeIf([](const auto& it) {
		const auto state = it.value().report.state;
		return state != GHOSTTY_PROGRAM_STATUS_STATE_DONE && state != GHOSTTY_PROGRAM_STATUS_STATE_ERROR;
	});
}

ProgramStatus::Summary ProgramStatus::summary() const {
	Summary result;
	const Record* attention = nullptr;
	int working = 0;
	for (const auto& record: this->mRecords) {
		switch (record.report.state) {
		case GHOSTTY_PROGRAM_STATUS_STATE_WORKING:
			working++;
			result.progress = record.report.progress;
			break;
		case GHOSTTY_PROGRAM_STATUS_STATE_BLOCKED:
		case GHOSTTY_PROGRAM_STATUS_STATE_DONE:
		case GHOSTTY_PROGRAM_STATUS_STATE_ERROR:
			if (!attention || record.changed > attention->changed) attention = &record;
			break;
		default: break;
		}
	}
	result.working = working > 0;
	if (working > 1) {
		// The program itself speaks for its parts; parts alone have no common percentage.
		const auto root = this->mRecords.constFind(QString());
		const bool told = root != this->mRecords.cend() && root->report.state == GHOSTTY_PROGRAM_STATUS_STATE_WORKING;
		result.progress = told ? root->report.progress : -1;
	}
	if (!attention) return result;

	const auto& report = attention->report;
	if (report.state == GHOSTTY_PROGRAM_STATUS_STATE_DONE) result.attention = QStringLiteral("done");
	else if (report.state == GHOSTTY_PROGRAM_STATUS_STATE_ERROR) result.attention = QStringLiteral("error");
	else result.attention = QStringLiteral("blocked");
	if (report.kind == GHOSTTY_PROGRAM_STATUS_KIND_PERMISSION) result.kind = QStringLiteral("permission");
	else if (report.kind == GHOSTTY_PROGRAM_STATUS_KIND_QUESTION) result.kind = QStringLiteral("question");
	else if (report.kind == GHOSTTY_PROGRAM_STATUS_KIND_AUTH) result.kind = QStringLiteral("auth");
	const bool both = !report.title.isEmpty() && !report.message.isEmpty();
	result.text = both ? report.title + QStringLiteral(": ") + report.message : report.title + report.message;
	result.serial = attention->changed;
	result.fresh = !result.text.isEmpty() && attention->changed > this->mGoneSerial;
	return result;
}
