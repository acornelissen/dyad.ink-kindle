// dip-q1f.10: the reader's own pace, and the time left in the chapter.
#include <gtest/gtest.h>

#include "dyadink/ReadingPace.h"

using reading_pace::Pace;
using reading_pace::Tracker;

namespace {
// Reads `turns` spreads of `pages` pages at `msPerPage`, from `now`.
uint32_t readAt(Tracker& t, uint32_t now, const int turns, const int pages, const uint32_t msPerPage) {
  for (int i = 0; i < turns; ++i) {
    now += msPerPage * pages;
    t.turned(now, pages);
  }
  return now;
}
}  // namespace

TEST(ReadingPace, UnknownUntilAFewPagesAreRead) {
  Tracker t;
  t.restart(0);
  uint32_t now = readAt(t, 0, 2, 1, 60000);
  EXPECT_FALSE(t.pace().known());
  readAt(t, now, 1, 1, 60000);
  EXPECT_TRUE(t.pace().known());
  EXPECT_NEAR(t.pace().msPerPage, 60000, 1);
}

TEST(ReadingPace, ATwoPageTurnCountsTwoPages) {
  Tracker t;
  t.restart(0);
  uint32_t now = readAt(t, 0, 1, 2, 45000);
  EXPECT_FALSE(t.pace().known());  // two pages so far
  readAt(t, now, 1, 2, 45000);
  EXPECT_TRUE(t.pace().known());  // four
  EXPECT_EQ(t.pace().samples, 4);
  EXPECT_NEAR(t.pace().msPerPage, 45000, 1);
}

TEST(ReadingPace, ATwoPageTurnWeighsAsTwoOnePageTurns) {
  Tracker ones, twos;
  ones.restart(0);
  twos.restart(0);
  uint32_t a = readAt(ones, 0, 4, 1, 60000);
  uint32_t b = readAt(twos, 0, 2, 2, 60000);
  readAt(ones, a, 2, 1, 30000);
  readAt(twos, b, 1, 2, 30000);
  EXPECT_NEAR(ones.pace().msPerPage, twos.pace().msPerPage, 1);
}

TEST(ReadingPace, LimitsAreInclusive) {
  Tracker t;
  t.restart(0);
  t.turned(3000, 1);           // exactly the skim limit: counted
  t.turned(3000 + 300000, 1);  // exactly the break limit: counted
  EXPECT_EQ(t.pace().samples, 2);
  t.turned(3000 + 300000 + 2999, 1);           // just quicker than a skim
  t.turned(3000 + 300000 + 2999 + 300001, 1);  // just slower than a break
  EXPECT_EQ(t.pace().samples, 2);
}

TEST(ReadingPace, PagesLeftCountsThePageBeingRead) {
  EXPECT_EQ(reading_pace::pagesLeft(16.0f, 4), 12);
  EXPECT_EQ(reading_pace::pagesLeft(15.2f, 4), 12);  // an estimate still being laid out rounds up
  EXPECT_EQ(reading_pace::pagesLeft(5.0f, 9), 0);
}

TEST(ReadingPace, FollowsAChangeOfPaceGradually) {
  Tracker t;
  t.restart(0);
  uint32_t now = readAt(t, 0, 10, 1, 60000);
  now = readAt(t, now, 1, 1, 30000);
  EXPECT_LT(t.pace().msPerPage, 60000);
  EXPECT_GT(t.pace().msPerPage, 30000);
  readAt(t, now, 30, 1, 30000);
  EXPECT_NEAR(t.pace().msPerPage, 30000, 500);
}

TEST(ReadingPace, SkimmingAndWalkingAwayAreNotCounted) {
  Tracker t;
  t.restart(0);
  uint32_t now = readAt(t, 0, 5, 1, 60000);
  now = readAt(t, now, 5, 1, 1000);        // flicking through
  now = readAt(t, now, 1, 1, 30 * 60000);  // left on the table
  EXPECT_NEAR(t.pace().msPerPage, 60000, 1);
  EXPECT_EQ(t.pace().samples, 5);
}

TEST(ReadingPace, ATurnBeforeAnyRestartIsNotTimed) {
  Tracker t;
  t.turned(120000, 1);  // no start time yet
  EXPECT_EQ(t.pace().samples, 0);
}

TEST(ReadingPace, RestartDropsTheIntervalInProgress) {
  Tracker t;
  t.restart(0);
  uint32_t now = readAt(t, 0, 3, 1, 60000);
  t.restart(now + 200000);  // a jump, a chapter change, a menu
  t.turned(now + 260000, 1);
  EXPECT_NEAR(t.pace().msPerPage, 60000, 1);
  EXPECT_EQ(t.pace().samples, 4);
}

TEST(ReadingPace, StartsFromASavedPace) {
  Tracker t(Pace{50000, 12});
  EXPECT_TRUE(t.pace().known());
  EXPECT_EQ(reading_pace::minutesLeft(t.pace(), 6), 5);
}

TEST(ReadingPace, MinutesLeftRoundsUpAndNeedsAKnownPace) {
  EXPECT_EQ(reading_pace::minutesLeft(Pace{61000, 5}, 1), 2);
  EXPECT_EQ(reading_pace::minutesLeft(Pace{60000, 5}, 1), 1);
  EXPECT_EQ(reading_pace::minutesLeft(Pace{30000, 5}, 0), 0);
  EXPECT_EQ(reading_pace::minutesLeft(Pace{30000, 1}, 10), -1);  // unknown
  EXPECT_EQ(reading_pace::minutesLeft(Pace{30000, 5}, -3), 0);
}

TEST(ReadingPace, SavedPacesAreValidated) {
  EXPECT_TRUE(reading_pace::valid(Pace{40000, 9}));
  EXPECT_FALSE(reading_pace::valid(Pace{1, 9}));            // below the skim limit
  EXPECT_FALSE(reading_pace::valid(Pace{9e9f, 9}));         // beyond the walk-away limit
  EXPECT_FALSE(reading_pace::valid(Pace{0.0f / 0.0f, 9}));  // not a number
}

TEST(ReadingPace, TurnedReportsTheReadingTimeItCounted) {
  Tracker t;
  EXPECT_EQ(t.turned(60000, 1), 0u);  // not timed yet
  EXPECT_EQ(t.turned(120000, 2), 60000u);
  EXPECT_EQ(t.turned(121000, 1), 0u);               // a skim is not reading
  EXPECT_EQ(t.turned(121000 + 20 * 60000, 1), 0u);  // nor a break
}
