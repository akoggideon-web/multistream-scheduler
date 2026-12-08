// Standalone checks for the schedule maths. Build with -DBUILD_TESTS=ON.
#include "schedule.hpp"

#include <cstdio>

using namespace ms;

static int failures = 0;
#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			std::printf("FAIL line %d: %s\n", __LINE__, #cond); \
			++failures;                                          \
		}                                                            \
	} while (0)

static QDateTime at(int y, int mo, int d, int h, int mi, int s = 0)
{
	return QDateTime(QDate(y, mo, d), QTime(h, mi, s));
}

int main()
{
	// 2026-12-13 is a Sunday.
	ScheduledEvent sunday;
	sunday.repeat = Repeat::Weekly;
	sunday.weekdays = weekdayBit(7);
	sunday.time = QTime(9, 45);
	sunday.durationMinutes = 120;

	CHECK(nextOccurrence(sunday, at(2026, 12, 8, 12, 0)) == at(2026, 12, 13, 9, 45));
	CHECK(nextOccurrence(sunday, at(2026, 12, 13, 9, 45)) == at(2026, 12, 13, 9, 45));
	CHECK(nextOccurrence(sunday, at(2026, 12, 13, 9, 46)) == at(2026, 12, 20, 9, 45));
	CHECK(previousOccurrence(sunday, at(2026, 12, 8, 12, 0)) == at(2026, 12, 6, 9, 45));

	// Due exactly at start, and up to 15 minutes late, then not.
	CHECK(dueOccurrence(sunday, at(2026, 12, 13, 9, 44, 59)) == std::nullopt);
	CHECK(dueOccurrence(sunday, at(2026, 12, 13, 9, 45)) == at(2026, 12, 13, 9, 45));
	CHECK(dueOccurrence(sunday, at(2026, 12, 13, 10, 0)) == at(2026, 12, 13, 9, 45));
	CHECK(dueOccurrence(sunday, at(2026, 12, 13, 10, 0, 1)) == std::nullopt);

	// Once it has fired it is not due again.
	sunday.lastFiredMs = at(2026, 12, 13, 9, 45).toMSecsSinceEpoch();
	CHECK(dueOccurrence(sunday, at(2026, 12, 13, 9, 46)) == std::nullopt);
	CHECK(dueOccurrence(sunday, at(2026, 12, 20, 9, 45)) == at(2026, 12, 20, 9, 45));

	// Disabled events never fire.
	sunday.enabled = false;
	CHECK(dueOccurrence(sunday, at(2026, 12, 20, 9, 45)) == std::nullopt);

	// Short events: late-start window shrinks to the event length.
	ScheduledEvent shortEv;
	shortEv.repeat = Repeat::Daily;
	shortEv.time = QTime(18, 0);
	shortEv.durationMinutes = 5;
	CHECK(dueOccurrence(shortEv, at(2026, 12, 8, 18, 4)) == at(2026, 12, 8, 18, 0));
	CHECK(dueOccurrence(shortEv, at(2026, 12, 8, 18, 6)) == std::nullopt);

	// One-off.
	ScheduledEvent once;
	once.repeat = Repeat::Once;
	once.date = QDate(2026, 12, 24);
	once.time = QTime(19, 30);
	CHECK(nextOccurrence(once, at(2026, 12, 8, 0, 0)) == at(2026, 12, 24, 19, 30));
	CHECK(nextOccurrence(once, at(2026, 12, 25, 0, 0)) == std::nullopt);
	CHECK(dueOccurrence(once, at(2026, 12, 24, 19, 31)) == at(2026, 12, 24, 19, 30));

	// Weekly with no days selected is never scheduled.
	ScheduledEvent none;
	none.repeat = Repeat::Weekly;
	none.time = QTime(9, 0);
	CHECK(nextOccurrence(none, at(2026, 12, 8, 0, 0)) == std::nullopt);

	// Multi-day weekly (Wed + Sun).
	ScheduledEvent multi;
	multi.repeat = Repeat::Weekly;
	multi.weekdays = weekdayBit(3) | weekdayBit(7);
	multi.time = QTime(19, 0);
	CHECK(nextOccurrence(multi, at(2026, 12, 8, 20, 0)) == at(2026, 12, 9, 19, 0));
	CHECK(nextOccurrence(multi, at(2026, 12, 9, 20, 0)) == at(2026, 12, 13, 19, 0));

	// JSON round trip.
	multi.name = QStringLiteral("Midweek");
	multi.destinationIds = {QStringLiteral("a"), QStringLiteral("b")};
	multi.lastFiredMs = 1234567890123LL;
	ScheduledEvent back = ScheduledEvent::fromJson(multi.toJson());
	CHECK(back.name == multi.name && back.weekdays == multi.weekdays && back.time == multi.time);
	CHECK(back.destinationIds == multi.destinationIds && back.lastFiredMs == multi.lastFiredMs);

	CHECK(describeCountdown(3 * 86400 + 2 * 3600) == QStringLiteral("in 3d 2h"));
	CHECK(describeCountdown(252) == QStringLiteral("in 4m 12s"));

	std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "all schedule tests passed", failures,
		    failures == 1 ? "" : "s");
	return failures ? 1 : 0;
}
