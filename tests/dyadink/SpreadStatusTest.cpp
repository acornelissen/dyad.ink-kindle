// dip-7cg.30: the status bar split across a spread like a book's running heads,
// with one progress bar across both panels.
#include <gtest/gtest.h>

#include <string>

#include "dyadink/SpreadStatus.h"

using spread_status::Side;

namespace {
std::string folio(const Side side, const int page, const int count, const int percent, const bool showCount,
                  const bool showPercent) {
  char buf[32];
  spread_status::folio(buf, sizeof(buf), side, page, count, percent, showCount, showPercent);
  return buf;
}
}  // namespace

TEST(SpreadStatus, BarFillsPanelABeforePanelB) {
  EXPECT_EQ(spread_status::barFill(Side::Left, 0, 480), 0);
  EXPECT_EQ(spread_status::barFill(Side::Right, 0, 480), 0);
  EXPECT_EQ(spread_status::barFill(Side::Left, 25, 480), 240);
  EXPECT_EQ(spread_status::barFill(Side::Right, 25, 480), 0);
  EXPECT_EQ(spread_status::barFill(Side::Left, 50, 480), 480);
  EXPECT_EQ(spread_status::barFill(Side::Right, 50, 480), 0);
  EXPECT_EQ(spread_status::barFill(Side::Left, 75, 480), 480);
  EXPECT_EQ(spread_status::barFill(Side::Right, 75, 480), 240);
  EXPECT_EQ(spread_status::barFill(Side::Left, 100, 480), 480);
  EXPECT_EQ(spread_status::barFill(Side::Right, 100, 480), 480);
}

TEST(SpreadStatus, BarIsContinuousAcrossTheHinge) {
  for (int percent = 0; percent <= 100; ++percent) {
    const int left = spread_status::barFill(Side::Left, percent, 480);
    const int right = spread_status::barFill(Side::Right, percent, 480);
    EXPECT_TRUE(right == 0 || left == 480) << percent << "%: panel B fills before panel A is full";
    EXPECT_EQ(left + right, 2 * 480 * percent / 100) << percent << "%";
  }
}

TEST(SpreadStatus, BarClampsOutOfRangeProgress) {
  EXPECT_EQ(spread_status::barFill(Side::Left, -5, 480), 0);
  EXPECT_EQ(spread_status::barFill(Side::Right, 140, 480), 480);
}

TEST(SpreadStatus, ChapterLengthAndPercentShowOnceOnPanelB) {
  EXPECT_EQ(folio(Side::Left, 3, 16, 23, true, true), "3");
  EXPECT_EQ(folio(Side::Right, 4, 16, 23, true, true), "4/16  23%");
}

TEST(SpreadStatus, FolioFollowsTheStatusBarSettings) {
  EXPECT_EQ(folio(Side::Left, 3, 16, 23, true, false), "3");
  EXPECT_EQ(folio(Side::Right, 4, 16, 23, true, false), "4/16");
  EXPECT_EQ(folio(Side::Left, 3, 16, 23, false, true), "");
  EXPECT_EQ(folio(Side::Right, 4, 16, 23, false, true), "23%");
  EXPECT_EQ(folio(Side::Left, 3, 16, 23, false, false), "");
  EXPECT_EQ(folio(Side::Right, 4, 16, 23, false, false), "");
}

TEST(SpreadStatus, ChapterMarkTracksPageWithinTheTextHeight) {
  constexpr int height = 716;
  EXPECT_EQ(spread_status::edgeOffset(1, 5, height), 0);
  EXPECT_EQ(spread_status::edgeOffset(3, 5, height), 350);
  EXPECT_EQ(spread_status::edgeOffset(5, 5, height) + spread_status::EDGE_HEIGHT, height);
  EXPECT_EQ(spread_status::edgeOffset(1, 1, height) + spread_status::EDGE_HEIGHT, height);
  EXPECT_EQ(spread_status::edgeOffset(60000, 60000, height), 700);
}

TEST(SpreadStatus, ChapterMarkAvoidsTheHingeAndUsesTheRightEdgeOnASinglePage) {
  EXPECT_EQ(spread_status::edgeSide(true, false, false), Side::Left);
  EXPECT_EQ(spread_status::edgeSide(true, true, false), Side::Right);
  EXPECT_EQ(spread_status::edgeSide(true, false, true), Side::Right);
  EXPECT_EQ(spread_status::edgeSide(true, true, true), Side::Left);
  for (const bool mirrored : {false, true}) {
    EXPECT_EQ(spread_status::edgeSide(false, false, mirrored), Side::Right);
    EXPECT_EQ(spread_status::edgeSide(false, true, mirrored), Side::Right);
  }
}
