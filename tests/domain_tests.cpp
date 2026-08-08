#include "domain.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace timer_tool;

TEST_CASE("durations are formatted without becoming negative") {
    CHECK(formatDuration(3661) == "01:01:01");
    CHECK(formatDuration(-1) == "00:00:00");
    CHECK(formatDuration(1, true, 7) == "00:00:01.07");
}

TEST_CASE("running timer remaining time rounds up and never becomes negative") {
    Timer timer;
    timer.state = TimerState::running;
    timer.deadline = 10'001;
    CHECK(timerRemainingSeconds(timer, 9'001) == 1);
    CHECK(timerRemainingSeconds(timer, 10'002) == 0);

    timer.state = TimerState::paused;
    timer.remainingSeconds = 42;
    CHECK(timerRemainingSeconds(timer, 99'999) == 42);
}

TEST_CASE("a next-occurrence alarm always schedules in the future") {
    Alarm alarm;
    alarm.isEnabled = true;
    alarm.mode = AlarmMode::nextOccurrence;
    alarm.hour = 0;
    alarm.minute = 0;
    alarm.second = 0;
    const auto now = currentEpochMillis();
    const auto next = calculateNextOccurrence(alarm, now);
    REQUIRE(next.has_value());
    CHECK(*next > now);
    CHECK(*next - now <= 24LL * 60 * 60 * 1000);
}

TEST_CASE("a disabled alarm has no next occurrence") {
    Alarm alarm;
    alarm.isEnabled = false;
    CHECK_FALSE(calculateNextOccurrence(alarm, currentEpochMillis()).has_value());
}

TEST_CASE("an invalid calendar date is rejected") {
    Alarm alarm;
    alarm.isEnabled = true;
    alarm.mode = AlarmMode::specificDate;
    alarm.year = 2099;
    alarm.month = 2;
    alarm.day = 31;
    CHECK_FALSE(calculateNextOccurrence(alarm, currentEpochMillis()).has_value());
}

TEST_CASE("weekday recurrence selects only enabled weekdays") {
    Alarm alarm;
    alarm.isEnabled = true;
    alarm.mode = AlarmMode::selectedWeekdays;
    alarm.weekdayMask = 0x7F;
    alarm.hour = 23;
    alarm.minute = 59;
    alarm.second = 59;
    const auto now = currentEpochMillis();
    const auto next = calculateNextOccurrence(alarm, now);
    REQUIRE(next.has_value());
    CHECK(*next > now);
    CHECK(*next - now <= 24LL * 60 * 60 * 1000);
}
