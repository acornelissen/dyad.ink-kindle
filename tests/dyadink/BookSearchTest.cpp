// dyad.ink in-book search: the order chapters are scanned in (dip-q1f.31).
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "dyadink/BookSearch.h"

using book_search::Cursor;

namespace {
struct Step {
  int spine;
  uint32_t min;
  uint32_t end;
  bool operator==(const Step& o) const { return spine == o.spine && min == o.min && end == o.end; }
};

// Every step of a scan that never hits the limit.
std::vector<Step> walk(Cursor cursor) {
  std::vector<Step> steps;
  while (!cursor.done()) {
    steps.push_back({cursor.spine(), cursor.minOffset(), cursor.endOffset()});
    cursor.advance(false, 0);
  }
  return steps;
}
constexpr uint32_t END = UINT32_MAX;
}  // namespace

TEST(BookSearch, ScansFromTheReadersPlaceOnwardThenRoundToIt) {
  // Five chapters, reading chapter 2 at offset 400.
  const std::vector<Step> expected = {{2, 400, END}, {3, 0, END}, {4, 0, END}, {0, 0, END}, {1, 0, END}, {2, 0, 400}};
  EXPECT_EQ(walk(Cursor{5, 2, 400}), expected);
}

TEST(BookSearch, AtAChapterStartNoWrapIsNeeded) {
  const std::vector<Step> expected = {{1, 0, END}, {2, 0, END}, {0, 0, END}};
  EXPECT_EQ(walk(Cursor{3, 1, 0}), expected);
}

TEST(BookSearch, AOneChapterBookScansAfterThenBeforeTheReadersPlace) {
  const std::vector<Step> expected = {{0, 90, END}, {0, 0, 90}};
  EXPECT_EQ(walk(Cursor{1, 0, 90}), expected);
}

TEST(BookSearch, ABookWithNoChaptersIsDoneAtOnce) { EXPECT_TRUE(Cursor{}.done()); }

TEST(BookSearch, APauseResumesInTheSameChapterAfterTheLastHit) {
  Cursor cursor{4, 1, 100};
  cursor.advance(false, 0);  // chapter 1 done
  EXPECT_EQ(cursor.spine(), 2);
  cursor.advance(true, 750);  // the limit stopped chapter 2 at a hit at 750
  EXPECT_EQ(cursor.spine(), 2);
  EXPECT_EQ(cursor.minOffset(), 751u);
  cursor.advance(false, 0);  // the rest of chapter 2 done
  EXPECT_EQ(cursor.spine(), 3);
  EXPECT_EQ(cursor.minOffset(), 0u);
}

TEST(BookSearch, APauseInTheFirstChapterKeepsTheLaterOfTheTwoStarts) {
  Cursor cursor{4, 1, 100};
  EXPECT_EQ(cursor.minOffset(), 100u);
  cursor.advance(true, 500);
  EXPECT_EQ(cursor.minOffset(), 501u);
}

TEST(BookSearch, APauseInTheWrapStillEndsAtTheReadersPlace) {
  Cursor cursor{2, 0, 900};
  cursor.advance(false, 0);
  cursor.advance(false, 0);  // now the wrap: chapter 0 up to 900
  ASSERT_FALSE(cursor.done());
  cursor.advance(true, 300);
  EXPECT_EQ(cursor.spine(), 0);
  EXPECT_EQ(cursor.minOffset(), 301u);
  EXPECT_EQ(cursor.endOffset(), 900u);
  cursor.advance(false, 0);
  EXPECT_TRUE(cursor.done());
}

TEST(BookSearch, CountsChaptersDoneForTheProgressLine) {
  Cursor cursor{3, 2, 10};
  EXPECT_EQ(cursor.stepsDone(), 0);
  cursor.advance(false, 0);
  cursor.advance(false, 0);
  cursor.advance(false, 0);
  cursor.advance(false, 0);
  EXPECT_EQ(cursor.stepsDone(), 3);  // the wrap is not a fourth chapter
}

TEST(BookSearch, ARowLabelStartsAWordOrTwoBeforeThePhrase) {
  const std::string snippet = "It was the best of times, it was the worst of times, it was the age of wisdom";
  const size_t at = snippet.find("worst");
  EXPECT_EQ(snippet.substr(book_search::rowLabelStart(snippet, at)),
            "it was the worst of times, it was the age of wisdom");
}

TEST(BookSearch, ARowLabelNearTheSnippetStartIsTheWholeSnippet) {
  const std::string snippet = "Call me Ishmael. Some years ago";
  EXPECT_EQ(book_search::rowLabelStart(snippet, snippet.find("Ishmael")), 0u);
}

TEST(BookSearch, ARowLabelWithNoSpaceBeforeThePhraseStartsAtThePhrase) {
  const std::string snippet = std::string(40, 'x') + "needle and thread";
  EXPECT_EQ(snippet.substr(book_search::rowLabelStart(snippet, 40)), "needle and thread");
}

TEST(BookSearch, TheProgressLineNeverCountsPastTheLastChapter) {
  Cursor cursor{3, 2, 10};
  EXPECT_EQ(book_search::chapterNumberShown(cursor), 1);
  cursor.advance(false, 0);
  cursor.advance(false, 0);
  EXPECT_EQ(book_search::chapterNumberShown(cursor), 3);
  cursor.advance(false, 0);  // the wrap
  EXPECT_EQ(book_search::chapterNumberShown(cursor), 3);
}

TEST(BookSearch, OnlyCompleteSearchesCanReportNoMatches) {
  using book_search::Notice;
  using book_search::notice;
  EXPECT_EQ(notice(0, false, 0), Notice::None);
  EXPECT_EQ(notice(book_search::PAGE_HITS, false, 0), Notice::None);
  EXPECT_EQ(notice(book_search::MAX_HITS, false, 0), Notice::Limit);
  EXPECT_EQ(notice(54, true, 0), Notice::Limit);
  EXPECT_EQ(notice(0, false, 1), Notice::Skipped);
  EXPECT_EQ(notice(5, false, 1), Notice::Skipped);
  EXPECT_EQ(notice(book_search::MAX_HITS, false, 2), Notice::LimitAndSkipped);
  EXPECT_EQ(notice(54, true, 2), Notice::LimitAndSkipped);
}
