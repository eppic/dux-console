#include <QTest>

#include "programstatus.hpp"

class TstProgramStatus: public QObject {
	Q_OBJECT

	static constexpr auto Idle = GHOSTTY_PROGRAM_STATUS_STATE_IDLE;
	static constexpr auto Working = GHOSTTY_PROGRAM_STATUS_STATE_WORKING;
	static constexpr auto Done = GHOSTTY_PROGRAM_STATUS_STATE_DONE;
	static constexpr auto Blocked = GHOSTTY_PROGRAM_STATUS_STATE_BLOCKED;
	static constexpr auto Error = GHOSTTY_PROGRAM_STATUS_STATE_ERROR;
	static constexpr auto Clear = GHOSTTY_PROGRAM_STATUS_STATE_CLEAR;
	static constexpr auto None = GHOSTTY_PROGRAM_STATUS_KIND_NONE;

private slots:
	void aReportReplacesTheOneBefore() {
		ProgramStatus s;
		QCOMPARE(s.summary(), ProgramStatus::Summary {});
		s.apply({Blocked, GHOSTTY_PROGRAM_STATUS_KIND_QUESTION, -1, "", "Deploy", "Which one?"});
		QCOMPARE(s.summary().attention, QString("blocked"));
		QCOMPARE(s.summary().kind, QString("question"));
		QCOMPARE(s.summary().text, QString("Deploy: Which one?"));
		s.apply({Blocked});
		QCOMPARE(s.summary().kind, QString());
		QCOMPARE(s.summary().text, QString());
		s.apply({Idle});
		QCOMPARE(s.summary().attention, QString());
		QCOMPARE(s.count(), 1);
	}

	void onlyNewsCount() {
		ProgramStatus s;
		s.apply({Blocked, None, 10, "", "", "a"});
		const auto first = s.summary().serial;
		s.apply({Blocked, None, 20, "", "", "a"});
		QCOMPARE(s.summary().serial, first);
		s.apply({Blocked, None, 20, "", "", "b"});
		QVERIFY(s.summary().serial > first);
	}

	void theNewestReasonToLookWins() {
		ProgramStatus s;
		s.apply({Blocked, None, -1, "a", "", "first"});
		s.apply({Done, None, -1, "b", "", "second"});
		s.apply({Blocked, None, -1, "a", "", "first"});
		QCOMPARE(s.summary().text, QString("second"));
		s.apply({Clear, None, -1, "b"});
		QCOMPARE(s.summary().text, QString("first"));
	}

	void clearTakesTheChildrenToo() {
		ProgramStatus s;
		for (const auto* id: {"", "build", "build/test", "builder"}) s.apply({Working, None, -1, id});
		s.apply({Clear, None, -1, "build"});
		QCOMPARE(s.count(), 2);
		s.apply({Clear});
		QCOMPARE(s.count(), 0);
	}

	void progressOfSeveral() {
		ProgramStatus s;
		s.apply({Working, None, 30, "a"});
		QCOMPARE(s.summary().progress, 30);
		s.apply({Working, None, 60, "b"});
		QVERIFY(s.summary().working);
		QCOMPARE(s.summary().progress, -1);
		s.apply({Working, None, 45, ""});
		QCOMPARE(s.summary().progress, 45);
	}

	void resultsOutliveTheProgram() {
		ProgramStatus s;
		s.apply({Working, None, -1, "a"});
		s.apply({Blocked, None, -1, "b"});
		s.apply({Error, None, -1, "c", "", "broken"});
		QVERIFY(s.summary().fresh);
		s.programsGone();
		QCOMPARE(s.count(), 1);
		QCOMPARE(s.summary().attention, QString("error"));
		QVERIFY(!s.summary().fresh);
		QVERIFY(!s.summary().working);
	}

	void theOldestGoesWhenThereAreTooMany() {
		ProgramStatus s;
		s.apply({Error, None, -1, "first"});
		for (int i = 0; i < 1000; i++) s.apply({Working, None, -1, QString::number(i)});
		QCOMPARE(s.count(), 256);
		QCOMPARE(s.summary().attention, QString());
	}
};

QTEST_GUILESS_MAIN(TstProgramStatus)
#include "tst_programstatus.moc"
