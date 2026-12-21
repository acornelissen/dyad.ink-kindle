// dip-q1f.16: back to where the reader was before a jump.
#include <gtest/gtest.h>

#include "dyadink/JumpBack.h"

using jump_back::Position;
using jump_back::Tracker;

TEST(JumpBack, PageTurnsAreNotJumps) {
  EXPECT_FALSE(jump_back::isJump({3, 10, 40}, {3, 12, 40}));  // a spread
  EXPECT_FALSE(jump_back::isJump({3, 10, 40}, {3, 11, 40}));  // a staggered turn
  EXPECT_FALSE(jump_back::isJump({3, 10, 40}, {3, 8, 40}));   // back a spread
  EXPECT_FALSE(jump_back::isJump({3, 10, 40}, {3, 10, 40}));  // a redraw
}

TEST(JumpBack, TurningIntoTheNextOrLastChapterIsNotAJump) {
  EXPECT_FALSE(jump_back::isJump({3, 38, 40}, {4, 0, 25}));
  EXPECT_FALSE(jump_back::isJump({3, 39, 40}, {4, 1, 25}));
  EXPECT_FALSE(jump_back::isJump({4, 0, 25}, {3, 38, 40}));
  EXPECT_FALSE(jump_back::isJump({4, 1, 25}, {3, 39, 40}));
}

TEST(JumpBack, ALongWayIsAJump) {
  EXPECT_TRUE(jump_back::isJump({3, 10, 40}, {3, 30, 40}));  // within the chapter
  EXPECT_TRUE(jump_back::isJump({3, 10, 40}, {4, 0, 25}));   // a chapter skip from the middle
  EXPECT_TRUE(jump_back::isJump({3, 38, 40}, {4, 12, 25}));
  EXPECT_TRUE(jump_back::isJump({3, 10, 40}, {9, 0, 12}));  // the contents
  EXPECT_TRUE(jump_back::isJump({9, 0, 12}, {3, 10, 40}));
}

TEST(JumpBack, ALaidOutAgainChapterIsNotAJump) {
  // A new font size re-paginates the chapter: the page moves, the place does not.
  EXPECT_FALSE(jump_back::isJump({3, 10, 40, 1}, {3, 25, 90, 2}));
}

TEST(JumpBack, AJumpInAChapterStillBeingLaidOutIsAJump) {
  // The chapter grows under the reader; the pages it has keep their numbers.
  EXPECT_FALSE(jump_back::isJump({3, 10, 40, 1, false}, {3, 12, 48, 1, false}));
  EXPECT_TRUE(jump_back::isJump({3, 10, 40, 1, false}, {3, 30, 48, 1, false}));
}

TEST(JumpBack, LeavingAnUnfinishedChapterIsAJump) {
  // Page turns stay in a chapter until it is laid out, so leaving from the
  // edge of what is laid out so far is a skip, not reading on.
  EXPECT_TRUE(jump_back::isJump({3, 38, 40, 1, false}, {4, 0, 25, 1}));
  EXPECT_FALSE(jump_back::isJump({3, 38, 40, 1, true}, {4, 0, 25, 1}));
}

TEST(JumpBack, JumpingIntoAnUnfinishedChapterBeforeIsAJump) {
  // Its edge so far is not its last page: only a finished chapter's last
  // spread is where a backward turn lands.
  EXPECT_TRUE(jump_back::isJump({4, 0, 25, 1}, {3, 38, 40, 1, false}));
  EXPECT_FALSE(jump_back::isJump({4, 0, 25, 1}, {3, 38, 40, 1, true}));
}

TEST(JumpBack, BackFromASkipOffAnUnfinishedChapterToggles) {
  Tracker t;
  t.shown({3, 38, 40, 1, false});  // the laid-out edge of chapter 3
  t.shown({4, 0, 25, 1});          // a skip: recorded
  const Position back = t.back();
  ASSERT_EQ(back.spine, 3);
  t.shown(back);  // back to chapter 3, still unfinished
  EXPECT_EQ(t.back().spine, 4);
}

TEST(JumpBack, ReadingThroughAnEmptyChapterIsNotAJump) {
  Tracker t;
  t.shown({3, 39, 40});
  t.shown({4, 0, 0});  // nothing to lay out: the reader shows it is empty
  t.shown({5, 0, 10});
  t.shown({4, 0, 0});
  t.shown({3, 39, 40});
  EXPECT_FALSE(t.canGoBack());
}

TEST(JumpBack, TheReadersOwnRepositionIsNotAJump) {
  // After a re-layout the reader moves to the page that holds the text it showed.
  Tracker t;
  t.shown({3, 10, 40, 2});
  t.moved({3, 25, 40, 2});
  t.shown({3, 26, 40, 2});
  EXPECT_FALSE(t.canGoBack());
}

TEST(JumpBack, NothingToGoBackToAtFirst) {
  Tracker t;
  EXPECT_FALSE(t.canGoBack());
  t.shown({3, 10, 40});
  t.shown({3, 12, 40});
  EXPECT_FALSE(t.canGoBack());
}

TEST(JumpBack, BackGoesToWhereTheJumpLeft) {
  Tracker t;
  t.shown({3, 10, 40});
  t.shown({3, 12, 40});
  t.shown({9, 0, 12});  // the contents
  ASSERT_TRUE(t.canGoBack());
  const Position back = t.back();
  EXPECT_EQ(back.spine, 3);
  EXPECT_EQ(back.page, 12);
}

TEST(JumpBack, ReadingOnAfterAJumpKeepsTheWayBack) {
  Tracker t;
  t.shown({3, 12, 40});
  t.shown({9, 0, 12});
  t.shown({9, 2, 12});
  t.shown({9, 4, 12});
  EXPECT_EQ(t.back().page, 12);
}

TEST(JumpBack, GoingBackIsItselfAJumpSoItToggles) {
  Tracker t;
  t.shown({3, 12, 40});
  t.shown({9, 4, 12});
  t.shown(t.back());  // back to 3:12
  const Position again = t.back();
  EXPECT_EQ(again.spine, 9);
  EXPECT_EQ(again.page, 4);
}

TEST(JumpBack, ANewJumpReplacesTheWayBack) {
  Tracker t;
  t.shown({3, 12, 40});
  t.shown({9, 4, 12});
  t.shown({15, 0, 30});
  EXPECT_EQ(t.back().spine, 9);
}

TEST(JumpBack, TheReadersOwnMoveIsKnownThroughTheSpreadsSnap) {
  // Moved to page 37 after a re-layout; whole spreads show it from 36.
  EXPECT_TRUE(jump_back::isOwnMove(36, 37, true));
  EXPECT_TRUE(jump_back::isOwnMove(36, 36, true));
  EXPECT_FALSE(jump_back::isOwnMove(36, 37, false));  // one page at a time shows 37
  EXPECT_FALSE(jump_back::isOwnMove(34, 37, true));   // another spread
  EXPECT_FALSE(jump_back::isOwnMove(0, -1, true));    // no move recorded
}
