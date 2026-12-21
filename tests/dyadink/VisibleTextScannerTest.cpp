// The chapter text scan behind in-book search: its offsets must be the ones
// ChapterHtmlSlimParser gives pages.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "Epub/PhraseMatcher.h"
#include "Epub/VisibleTextScanner.h"

namespace {
struct Collected final : VisibleTextSink {
  std::string text;  // every visible codepoint, as counted
  std::vector<uint32_t> runStarts;
  int breaks = 0;
  void onVisibleText(const char* utf8, size_t len, uint32_t firstOffset) override {
    runStarts.push_back(firstOffset);
    text.append(utf8, len);
  }
  void onBlockBreak() override { breaks++; }
};

// Feeds the document `chunk` bytes at a time.
Collected scan(const std::string& xhtml, const size_t chunk, uint32_t* total = nullptr, bool* ok = nullptr) {
  Collected sink;
  VisibleTextScanner scanner(sink);
  for (size_t at = 0; at < xhtml.size(); at += chunk) {
    scanner.write(reinterpret_cast<const uint8_t*>(xhtml.data()) + at, std::min(chunk, xhtml.size() - at));
  }
  const bool finished = scanner.finish();
  if (ok) *ok = finished;
  if (total) *total = scanner.visibleTextOffset();
  return sink;
}

std::vector<textsearch::Hit> search(const std::string& xhtml, const std::string& phrase) {
  std::vector<textsearch::Hit> hits;
  textsearch::PhraseMatcher matcher(phrase, hits, 20);
  matcher.beginChapter();
  VisibleTextScanner scanner(matcher);
  scanner.write(reinterpret_cast<const uint8_t*>(xhtml.data()), xhtml.size());
  scanner.finish();
  matcher.endChapter();
  return hits;
}

// The fixture and offsets of test/koreader_xpath_resolver, which follow the
// layout parser: every body codepoint counts, formatting whitespace included.
//   0 "\n"   1 "\n"   2 "3"   3 " "   4 "\n"   5-13 "She drove"   14-26 " back to D.C."
//   27 "\n"  28-33 "“Who?”"   34 "\n"
constexpr char kKindleDivSpanFixture[] =
    "<html xmlns=\"http://www.w3.org/1999/xhtml\"><body class=\"calibre\">\n"
    "<p id=\"filepos1\" class=\"calibre1\"></p>\n"
    "<div class=\"calibre8\"><span class=\"calibre9\">3</span></div><div class=\"calibre10\"> </div>\n"
    "<div class=\"calibre12\"><span class=\"calibre6\"><span class=\"bold\">She drove</span> back to "
    "D.C.</span></div>\n"
    "<div class=\"calibre12\"><span class=\"calibre6\">\xE2\x80\x9CWho?\xE2\x80\x9D</span></div>\n"
    "</body></html>";

// As EPUB chapters carry it. Without a DOCTYPE the XML parser rejects any
// entity outside the XML five, for the layout parser too.
constexpr char kDoctype[] =
    "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.1//EN\" \"http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd\">";
}  // namespace

TEST(VisibleTextScanner, CountsEveryBodyCodepointAsTheLayoutParserDoes) {
  uint32_t total = 0;
  bool ok = false;
  const Collected got = scan(kKindleDivSpanFixture, 4096, &total, &ok);
  EXPECT_TRUE(ok);
  EXPECT_EQ(total, 35u);
  EXPECT_EQ(got.text, "\n\n3 \nShe drove back to D.C.\n\xE2\x80\x9CWho?\xE2\x80\x9D\n");
}

TEST(VisibleTextScanner, AHitCarriesTheLayoutParsersOffset) {
  const auto drove = search(kKindleDivSpanFixture, "she drove");
  ASSERT_EQ(drove.size(), 1u);
  EXPECT_EQ(drove[0].offset, 5u);
  const auto who = search(kKindleDivSpanFixture, "who?");
  ASSERT_EQ(who.size(), 1u);
  EXPECT_EQ(who[0].offset, 29u);  // after the opening quote at 28
  const auto dc = search(kKindleDivSpanFixture, "back to d.c.");
  ASSERT_EQ(dc.size(), 1u);
  EXPECT_EQ(dc[0].offset, 15u);
}

TEST(VisibleTextScanner, ChunkingDoesNotChangeTheResult) {
  uint32_t whole = 0;
  uint32_t byByte = 0;
  const Collected a = scan(kKindleDivSpanFixture, 4096, &whole);
  const Collected b = scan(kKindleDivSpanFixture, 1, &byByte);
  EXPECT_EQ(whole, byByte);
  EXPECT_EQ(a.text, b.text);
}

TEST(VisibleTextScanner, LeavesOutTheHeadAndNonVisibleElements) {
  uint32_t total = 0;
  const Collected got = scan(
      "<html><head><title>Title</title><style>p{}</style></head>"
      "<body><p>a<script>x()</script><style>q{}</style><ruby>b<rp>(</rp><rt>c</rt><rp>)</rp></ruby>d</p></body></html>",
      4096, &total);
  EXPECT_EQ(got.text, "abcd");
  EXPECT_EQ(total, 4u);
}

TEST(VisibleTextScanner, MatchesBodyInAnyCaseOnOpening) {
  uint32_t total = 0;
  scan("<html><BODY><p>ab</p></BODY></html>", 4096, &total);
  EXPECT_EQ(total, 2u);
}

TEST(VisibleTextScanner, ExpandsEntitiesToOneCodepointEach) {
  uint32_t total = 0;
  const Collected got =
      scan(std::string(kDoctype) + "<html><body><p>a&amp;b&nbsp;c&eacute;</p></body></html>", 4096, &total);
  EXPECT_EQ(got.text,
            "a&b\xC2\xA0"
            "c\xC3\xA9");
  EXPECT_EQ(total, 6u);
}

TEST(VisibleTextScanner, KeepsAnUnknownEntityAsWritten) {
  uint32_t total = 0;
  const Collected got = scan(std::string(kDoctype) + "<html><body><p>a&bogus;b</p></body></html>", 4096, &total);
  EXPECT_EQ(got.text, "a&bogus;b");
  EXPECT_EQ(total, 9u);
}

TEST(VisibleTextScanner, CountsMultibyteTextByCodepoint) {
  uint32_t total = 0;
  scan("<html><body><p>\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80</p></body></html>", 4096, &total);
  EXPECT_EQ(total, 3u);
}

TEST(VisibleTextScanner, ReportsBlockBoundaries) {
  const Collected got = scan("<html><body><p>the end</p><p>less<br/>sea</p></body></html>", 4096);
  EXPECT_GE(got.breaks, 4);
  EXPECT_TRUE(search("<html><body><p>the end</p><p>less sea</p></body></html>", "endless").empty());
  EXPECT_EQ(search("<html><body><p>the end</p><p>less sea</p></body></html>", "end less").size(), 1u);
  EXPECT_TRUE(search("<html><body><p>one<br/>two</p></body></html>", "onetwo").empty());
}

TEST(VisibleTextScanner, AnInlineElementDoesNotSplitAWord) {
  const auto hits = search("<html><body><p>un<i>believ</i>able</p></body></html>", "unbelievable");
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].offset, 0u);
}

TEST(VisibleTextScanner, IgnoresWhatFollowsTheHtmlElement) {
  uint32_t total = 0;
  bool ok = false;
  scan("<html><body><p>ab</p></body></html><junk", 4096, &total, &ok);
  EXPECT_TRUE(ok);
  EXPECT_EQ(total, 2u);
}

TEST(VisibleTextScanner, ReportsBrokenMarkup) {
  bool ok = true;
  scan("<html><body><p>ab</q></body></html>", 4096, nullptr, &ok);
  EXPECT_FALSE(ok);
}

TEST(VisibleTextScanner, StopsWhenTheSinkHasEnough) {
  std::string xhtml = "<html><body>";
  for (int i = 0; i < 200; i++) xhtml += "<p>needle in the hay</p>";
  xhtml += "</body></html>";
  std::vector<textsearch::Hit> hits;
  textsearch::PhraseMatcher matcher("needle", hits, 3);
  matcher.beginChapter();
  VisibleTextScanner scanner(matcher);
  for (size_t at = 0; at < xhtml.size(); at += 64) {
    scanner.write(reinterpret_cast<const uint8_t*>(xhtml.data()) + at, std::min<size_t>(64, xhtml.size() - at));
  }
  scanner.finish();
  matcher.endChapter();
  EXPECT_EQ(hits.size(), 3u);
  EXPECT_LT(scanner.visibleTextOffset(), 1000u);  // far short of the chapter's 3600
  EXPECT_TRUE(scanner.ok());
  // A short write, so the source stops reading the chapter.
  EXPECT_EQ(scanner.write(reinterpret_cast<const uint8_t*>("<p>x</p>"), 8), 0u);
}
