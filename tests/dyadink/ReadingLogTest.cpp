// dip-q1f.12: minutes read each day, the daily goal and the streak.
#include <gtest/gtest.h>

#include "dyadink/ReadingLog.h"

using reading_log::Log;

namespace {
constexpr uint32_t MIN = 60000;
constexpr uint32_t GOAL = 20 * MIN;
}  // namespace

TEST(ReadingLog, DayNumbersCountFromTheEpoch) {
  EXPECT_EQ(reading_log::dayNumber(1970, 1, 1), 0);
  EXPECT_EQ(reading_log::dayNumber(1970, 1, 2), 1);
  EXPECT_EQ(reading_log::dayNumber(2000, 3, 1), 11017);
  EXPECT_EQ(reading_log::dayNumber(2026, 11, 3) - reading_log::dayNumber(2026, 11, 2), 1);
  EXPECT_EQ(reading_log::dayNumber(2027, 1, 1) - reading_log::dayNumber(2026, 12, 31), 1);
  EXPECT_EQ(reading_log::dayNumber(2024, 3, 1) - reading_log::dayNumber(2024, 2, 28), 2);  // a leap year
}

TEST(ReadingLog, DateOfIsDayNumberTheOtherWay) {
  const reading_log::Date epoch = reading_log::dateOf(0);
  EXPECT_EQ(epoch.year, 1970);
  EXPECT_EQ(epoch.month, 1);
  EXPECT_EQ(epoch.day, 1);
  const reading_log::Date before = reading_log::dateOf(-1);
  EXPECT_EQ(before.year, 1969);
  EXPECT_EQ(before.month, 12);
  EXPECT_EQ(before.day, 31);
  const reading_log::Date leap = reading_log::dateOf(reading_log::dayNumber(2028, 2, 29));
  EXPECT_EQ(leap.month, 2);
  EXPECT_EQ(leap.day, 29);
  // 2100 is not a leap year: 28 February is followed by 1 March.
  const reading_log::Date march = reading_log::dateOf(reading_log::dayNumber(2100, 2, 28) + 1);
  EXPECT_EQ(march.month, 3);
  EXPECT_EQ(march.day, 1);
  // Every day of three centuries: consecutive dates, each back to its number.
  reading_log::Date last = reading_log::dateOf(reading_log::dayNumber(1900, 1, 1) - 1);
  for (int32_t day = reading_log::dayNumber(1900, 1, 1); day < reading_log::dayNumber(2200, 1, 1); ++day) {
    const reading_log::Date d = reading_log::dateOf(day);
    ASSERT_EQ(reading_log::dayNumber(d.year, d.month, d.day), day);
    const bool nextDay = d.year == last.year && d.month == last.month && d.day == last.day + 1;
    const bool nextMonth = d.year == last.year && d.month == last.month + 1 && d.day == 1 && last.day >= 28;
    const bool nextYear = d.year == last.year + 1 && d.month == 1 && d.day == 1 && last.month == 12 && last.day == 31;
    ASSERT_TRUE(nextDay || nextMonth || nextYear) << d.year << "-" << d.month << "-" << d.day;
    last = d;
  }
}

TEST(ReadingLog, TodaysMinutesFillTheGoal) {
  Log log;
  reading_log::add(log, 100, 5 * MIN, GOAL);
  auto v = reading_log::view(log, 100, GOAL);
  EXPECT_EQ(v.percent, 25);
  EXPECT_EQ(v.streak, 0);
  reading_log::add(log, 100, 30 * MIN, GOAL);
  v = reading_log::view(log, 100, GOAL);
  EXPECT_EQ(v.percent, 100);  // capped
  EXPECT_EQ(v.streak, 1);
}

TEST(ReadingLog, ANewDayStartsEmpty) {
  Log log;
  reading_log::add(log, 100, 10 * MIN, GOAL);
  EXPECT_EQ(reading_log::view(log, 101, GOAL).percent, 0);
  reading_log::add(log, 101, 4 * MIN, GOAL);
  EXPECT_EQ(reading_log::view(log, 101, GOAL).percent, 20);
}

TEST(ReadingLog, StreakCountsDaysInARowThatMetTheGoal) {
  Log log;
  for (int day = 10; day <= 14; ++day) reading_log::add(log, day, GOAL, GOAL);
  EXPECT_EQ(reading_log::view(log, 14, GOAL).streak, 5);
  // The next morning, before reading: still a streak to keep.
  EXPECT_EQ(reading_log::view(log, 15, GOAL).streak, 5);
  // A day missed breaks it.
  EXPECT_EQ(reading_log::view(log, 16, GOAL).streak, 0);
  reading_log::add(log, 16, GOAL, GOAL);
  EXPECT_EQ(reading_log::view(log, 16, GOAL).streak, 1);
}

TEST(ReadingLog, MeetingTheGoalTwiceInADayCountsOnce) {
  Log log;
  reading_log::add(log, 50, GOAL, GOAL);
  reading_log::add(log, 50, GOAL, GOAL);
  EXPECT_EQ(reading_log::view(log, 50, GOAL).streak, 1);
}

TEST(ReadingLog, ClockGoingBackDoesNotCount) {
  Log log;
  reading_log::add(log, 50, GOAL, GOAL);
  reading_log::add(log, 40, 5 * MIN, GOAL);  // the clock was set back
  EXPECT_EQ(reading_log::view(log, 50, GOAL).streak, 1);
  EXPECT_EQ(reading_log::view(log, 50, GOAL).percent, 100);
}

TEST(ReadingLog, SavedLogsAreValidated) {
  Log log;
  reading_log::add(log, 20000, 5 * MIN, GOAL);
  EXPECT_TRUE(reading_log::valid(log));
  Log bad = log;
  bad.msToday = 25u * 60 * MIN;  // more than a day
  EXPECT_FALSE(reading_log::valid(bad));
  bad = log;
  bad.lastGoalDay = log.day + 1;  // a goal met in the future
  EXPECT_FALSE(reading_log::valid(bad));
  bad = log;
  bad.streak = 60000;
  EXPECT_FALSE(reading_log::valid(bad));
}

TEST(ReadingLog, AnyReadingShowsOnTheRing) {
  Log log;
  reading_log::add(log, 100, 3000, GOAL);  // three seconds of a twenty-minute goal
  EXPECT_EQ(reading_log::view(log, 100, GOAL).percent, 1);
  EXPECT_EQ(reading_log::view(Log{}, 100, GOAL).percent, 0);
}

TEST(ReadingLog, ASavedLogDatedAfterTodayStartsAgain) {
  Log saved;
  reading_log::add(saved, 200, GOAL, GOAL);
  EXPECT_EQ(reading_log::loaded(saved, 150).day, reading_log::NO_DAY);  // after today: started afresh
  EXPECT_EQ(reading_log::loaded(saved, 150).streak, 0);
  EXPECT_EQ(reading_log::loaded(saved, 200).streak, 1);                 // today: kept
  EXPECT_EQ(reading_log::loaded(saved, 201).streak, 1);                 // before today: kept
  EXPECT_EQ(reading_log::loaded(saved, reading_log::NO_DAY).day, 200);  // clock not set: kept
}

TEST(ReadingLog, TheStreakStopsAtItsCap) {
  reading_log::Log log;
  log.day = 99;
  log.lastGoalDay = 99;
  log.streak = reading_log::MAX_STREAK;
  reading_log::add(log, 100, GOAL, GOAL);
  EXPECT_EQ(log.streak, reading_log::MAX_STREAK);
  log.streak = reading_log::MAX_STREAK - 1;
  reading_log::add(log, 101, GOAL, GOAL);
  EXPECT_EQ(log.streak, reading_log::MAX_STREAK);
}
