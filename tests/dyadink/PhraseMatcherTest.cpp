// In-book search: finding a phrase in a chapter's visible text.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "Epub/PhraseMatcher.h"

using textsearch::Hit;
using textsearch::PhraseMatcher;

namespace {
// Feeds `runs` as successive text runs of one chapter, offsets counted in
// codepoints as VisibleTextScanner counts them.
std::vector<Hit> find(const std::string& phrase, const std::vector<std::string>& runs, const size_t maxHits = 20,
                      const uint32_t minOffset = 0, const uint32_t endOffset = UINT32_MAX) {
  std::vector<Hit> hits;
  PhraseMatcher matcher(phrase, hits, maxHits);
  matcher.beginChapter(minOffset, endOffset);
  uint32_t offset = 0;
  for (const std::string& run : runs) {
    if (run == "\x1f") {
      matcher.onBlockBreak();
      continue;
    }
    matcher.onVisibleText(run.data(), run.size(), offset);
    for (const char c : run) {
      if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) offset++;
    }
  }
  matcher.endChapter();
  return hits;
}

std::string matched(const Hit& hit) { return hit.snippet.substr(hit.matchStart, hit.matchLength); }
const std::string BREAK = "\x1f";
}  // namespace

TEST(PhraseMatcher, FindsAPhraseAndItsOffset) {
  const auto hits = find("white whale", {"Call me Ishmael. The white whale swam on."});
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].offset, 21u);
  EXPECT_EQ(matched(hits[0]), "white whale");
  EXPECT_EQ(hits[0].snippet, "Call me Ishmael. The white whale swam on.");
}

TEST(PhraseMatcher, IgnoresCase) {
  const auto hits = find("WHITE whale", {"the White Whale"});
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(matched(hits[0]), "White Whale");
}

TEST(PhraseMatcher, IgnoresAccentsBothWays) {
  EXPECT_EQ(find("cafe", {"au Caf\xC3\xA9 de Flore"}).size(), 1u);
  EXPECT_EQ(find("caf\xC3\xA9", {"the cafe"}).size(), 1u);
  // Decomposed in the book: e followed by a combining acute.
  const auto hits = find("cafe", {"un cafe\xCC\x81 noir"});
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].offset, 3u);
}

TEST(PhraseMatcher, FoldsGreekAndCyrillicCapitals) {
  EXPECT_EQ(find("\xD0\xBC\xD0\xB8\xD1\x80", {"\xD0\x9C\xD0\x98\xD0\xA0"}).size(), 1u);  // мир in МИР
  EXPECT_EQ(find("\xCE\xBB\xCF\x8C\xCE\xB3\xCE\xBF\xCF\x82", {"\xCE\x9B\xCF\x8C\xCE\xB3\xCE\xBF\xCF\x82"}).size(), 1u);
}

TEST(PhraseMatcher, FoldsStrokedLettersAndGreekAccents) {
  EXPECT_EQ(find("lodz", {"\xC5\x81\xC3\xB3"
                          "d\xC5\xBA"})
                .size(),
            1u);                                          // Łódź
  EXPECT_EQ(find("soren", {"S\xC3\xB8ren"}).size(), 1u);  // Søren
  EXPECT_EQ(find("\xCE\xBB\xCE\xBF\xCE\xB3\xCE\xBF\xCF\x83", {"\xCE\xBB\xCF\x8C\xCE\xB3\xCE\xBF\xCF\x82"}).size(),
            1u);  // λογοσ finds λόγος
}

TEST(PhraseMatcher, ZeroWidthMarksAreNeitherMatchedNorShown) {
  const auto hits = find("whale", {"the wh\xE2\x80\x8B"
                                   "ale"});
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].snippet, "the whale");
}

TEST(PhraseMatcher, MatchesInsideAWord) { EXPECT_EQ(find("art", {"a fresh start"}).size(), 1u); }

TEST(PhraseMatcher, MatchesAcrossInlineMarkup) {
  // "the <i>white</i> whale": three text runs.
  const auto hits = find("white whale", {"the ", "white", " whale"});
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].offset, 4u);
}

TEST(PhraseMatcher, AnyWhitespaceIsOneSpace) {
  const auto hits = find("white  whale", {"the white\n   whale"});
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].snippet, "the white whale");
}

TEST(PhraseMatcher, ABlockBoundarySeparatesWords) {
  // <p>the end</p><p>less sea</p> must not find "endless".
  EXPECT_EQ(find("endless", {"the end", BREAK, "less sea"}).size(), 0u);
  EXPECT_EQ(find("end less", {"the end", BREAK, "less sea"}).size(), 1u);
}

TEST(PhraseMatcher, SkipsSoftHyphens) {
  const auto hits = find("whale", {"the wha\xC2\xADle"});
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].offset, 4u);
  EXPECT_EQ(hits[0].snippet, "the whale");
}

TEST(PhraseMatcher, PlainQuotesFindCurlyOnes) { EXPECT_EQ(find("don't", {"I don\xE2\x80\x99t know"}).size(), 1u); }

TEST(PhraseMatcher, FindsEveryNonOverlappingHit) {
  const auto hits = find("aa", {"aaaa b aa"});
  ASSERT_EQ(hits.size(), 3u);
  EXPECT_EQ(hits[0].offset, 0u);
  EXPECT_EQ(hits[1].offset, 2u);
  EXPECT_EQ(hits[2].offset, 7u);
}

TEST(PhraseMatcher, StopsAtTheLimit) {
  std::vector<Hit> hits;
  PhraseMatcher matcher("a", hits, 2);
  matcher.beginChapter();
  const std::string text = "a a a a";
  EXPECT_FALSE(matcher.wantsStop());
  matcher.onVisibleText(text.data(), text.size(), 0);
  matcher.endChapter();
  EXPECT_TRUE(matcher.wantsStop());
  ASSERT_EQ(hits.size(), 2u);
  EXPECT_EQ(hits[1].offset, 2u);
}

TEST(PhraseMatcher, ReportsOnlyHitsInTheOffsetRange) {
  // "a" at 0, 2, 4, 6: resume after the hit at 2, stop before the one at 6.
  const auto hits = find("a", {"a a a a"}, 20, 3, 6);
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].offset, 4u);
}

TEST(PhraseMatcher, TrimsLongContextToWholeWords) {
  std::string before;
  for (int i = 0; i < 30; i++) before += "lorem ";
  std::string after;
  for (int i = 0; i < 60; i++) after += " ipsum";
  const auto hits = find("whale", {before + "whale" + after});
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(matched(hits[0]), "whale");
  EXPECT_EQ(hits[0].snippet.rfind("lorem ", 0), 0u);  // starts on a whole word
  EXPECT_EQ(hits[0].snippet.substr(hits[0].snippet.size() - 5), "ipsum");
  EXPECT_LT(hits[0].snippet.size(), 60u + 5u + 120u + 1u);
}

TEST(PhraseMatcher, AnEmptyOrOverlongPhraseMatchesNothing) {
  EXPECT_EQ(find("   ", {"a b c"}).size(), 0u);
  EXPECT_EQ(find(std::string(49, 'a'), {std::string(100, 'a')}).size(), 0u);
  EXPECT_EQ(find(std::string(48, 'a'), {std::string(100, 'a')}).size(), 2u);
}

TEST(PhraseMatcher, AHitAtTheChapterEndKeepsItsContext) {
  const auto hits = find("end", {"right at the end"});
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].snippet, "right at the end");
}
