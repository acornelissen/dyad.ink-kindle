// dip-q1f.3: the text of the note a footnote link points at, for panel B.
#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "dyadink/NoteText.h"

namespace {
std::string streamed(const std::string& html, const std::string& anchor, const size_t chunk) {
  note_text::Finder finder(anchor);
  for (size_t i = 0; i < html.size(); i += chunk) {
    if (!finder.feed(html.data() + i, std::min(chunk, html.size() - i))) break;
  }
  return finder.text();
}
}  // namespace

TEST(NoteText, BlockElementWithTheId) {
  const std::string html = "<p>Body.</p><aside epub:type=\"footnote\" id=\"fn1\"><p>1. A note.</p></aside><p>More.</p>";
  EXPECT_EQ(note_text::text(html, "fn1"), "1. A note.");
}

TEST(NoteText, InlineAnchorTakesItsParagraph) {
  // Calibre and older books: an empty or numbered <a id> at the start of the note's paragraph.
  const std::string html =
      "<div><p class=\"note\"><a id=\"n3\" href=\"#r3\">3</a> The third note.</p><p>Next.</p></div>";
  EXPECT_EQ(note_text::text(html, "n3"), "3 The third note.");
}

TEST(NoteText, EndnoteListItem) {
  const std::string html = "<ol><li id=\"en1\">First.</li><li id=\"en2\">Second <em>note</em>.</li></ol>";
  EXPECT_EQ(note_text::text(html, "en2"), "Second note.");
}

TEST(NoteText, NestedSameTagsCloseAtTheRightEnd) {
  const std::string html = "<div id=\"fn\"><div>Inner.</div> Outer tail.</div><div>Not part.</div>";
  EXPECT_EQ(note_text::text(html, "fn"), "Inner.\nOuter tail.");
}

TEST(NoteText, OldNameAttributeAndSingleQuotes) {
  EXPECT_EQ(note_text::text("<p><a name='x9'></a>Named note.</p>", "x9"), "Named note.");
}

TEST(NoteText, DoesNotMatchALongerId) {
  const std::string html = "<p id=\"fn10\">Ten.</p><p id=\"fn1\">One.</p>";
  EXPECT_EQ(note_text::text(html, "fn1"), "One.");
}

TEST(NoteText, MissingAnchorGivesNothing) {
  EXPECT_EQ(note_text::text("<p id=\"a\">A</p>", "b"), "");
  EXPECT_EQ(note_text::text("<p id=\"a\">A</p>", ""), "");
}

TEST(NoteText, EntitiesAreDecoded) {
  EXPECT_EQ(note_text::text("<p id=\"e\">Fish &amp; chips &#8212; cheap.</p>", "e"),
            "Fish & chips \xE2\x80\x94 cheap.");
}

TEST(NoteText, LongNotesAreCut) {
  std::string body(5000, 'x');
  const std::string html = "<p id=\"long\">" + body + "</p>";
  const std::string text = note_text::text(html, "long", 100);
  EXPECT_LE(text.size(), 100u + 3u);
  EXPECT_EQ(text.substr(text.size() - 3), "\xE2\x80\xA6");  // an ellipsis marks the cut
}

TEST(NoteText, StreamingFindsTheNoteAcrossChunkBoundaries) {
  std::string html = "<html><body>";
  for (int i = 0; i < 400; ++i) html += "<p id=\"p" + std::to_string(i) + "\">Paragraph " + std::to_string(i) + ".</p>";
  html += "<p><a id=\"target\"></a>The target note.</p>";
  for (int i = 0; i < 400; ++i) html += "<p>After.</p>";
  for (const size_t chunk : {1u, 7u, 64u, 512u, 4096u}) {
    EXPECT_EQ(streamed(html, "target", chunk), "The target note.") << chunk;
  }
}

TEST(NoteText, StreamingStopsOnceTheNoteIsComplete) {
  note_text::Finder finder("fn");
  const std::string head = "<p id=\"fn\">Done.</p>";
  EXPECT_FALSE(finder.feed(head.data(), head.size()));
  EXPECT_EQ(finder.text(), "Done.");
}

TEST(NoteText, StreamingKeepsABoundedWindow) {
  note_text::Finder finder("never");
  const std::string chunk(1000, 'y');
  for (int i = 0; i < 200; ++i) finder.feed(chunk.data(), chunk.size());
  EXPECT_LE(finder.bufferedBytes(), note_text::Finder::WINDOW + chunk.size());
  EXPECT_EQ(finder.text(), "");
}

TEST(NoteText, HardWrappedSourceReflows) {
  const std::string html = "<p id=\"w\">A note that the\n   book's source\r\n\twraps by hand.</p>";
  EXPECT_EQ(note_text::text(html, "w"), "A note that the book's source wraps by hand.");
}

TEST(NoteText, UnquotedIdIsFoundWhenStreamed) {
  EXPECT_EQ(streamed("<p>x</p><p id=fn7>Seven.</p><p>y</p>", "fn7", 3), "Seven.");
}

TEST(NoteText, DecoyMatchesDoNotUnboundTheWindow) {
  // Untrusted HTML: the anchor's text in a class, a title and body text, but no element with that id.
  note_text::Finder finder("fn1");
  const std::string decoys = "<p class=\"fn1\" title='fn1'>\"fn1\" fn1</p>";
  std::string filler;
  while (filler.size() < 4096) filler += "<p>Filler text for the chapter.</p>";
  for (int i = 0; i < 200; ++i) {
    finder.feed(decoys.data(), decoys.size());
    finder.feed(filler.data(), filler.size());
  }
  EXPECT_LE(finder.bufferedBytes(), note_text::Finder::WINDOW + filler.size() + decoys.size());
  EXPECT_EQ(finder.text(), "");
}

TEST(NoteText, ScanStopsAtItsCap) {
  note_text::Finder finder("never");
  const std::string chunk(4096, 'z');
  size_t fed = 0;
  while (finder.feed(chunk.data(), chunk.size())) {
    fed += chunk.size();
    ASSERT_LE(fed, note_text::Finder::MAX_SCAN);
  }
}

TEST(NoteText, SpreadNotesTakePanelAFirstEachOnce) {
  auto note = [](const char* number, const char* href) {
    FootnoteEntry e;
    strncpy(e.number, number, sizeof(e.number) - 1);
    strncpy(e.href, href, sizeof(e.href) - 1);
    return e;
  };
  const std::vector<FootnoteEntry> a = {note("1", "n.html#1"), note("2", "n.html#2")};
  const std::vector<FootnoteEntry> b = {note("2", "n.html#2"), note("3", "n.html#3")};
  const auto notes = note_text::spreadNotes(a, b, 16);
  ASSERT_EQ(notes.size(), 3u);
  EXPECT_STREQ(notes[0].number, "1");
  EXPECT_STREQ(notes[1].number, "2");
  EXPECT_STREQ(notes[2].number, "3");
  EXPECT_EQ(note_text::spreadNotes(a, b, 2).size(), 2u);
  EXPECT_TRUE(note_text::spreadNotes({}, {}, 16).empty());
}

TEST(NoteText, StreamingFindsANoteBeyondTheWindow) {
  std::string html;
  while (html.size() < 3 * note_text::Finder::WINDOW) html += "<p>Filler paragraph before the notes.</p>";
  html += "<aside id=\"far\">Far note.</aside><p>After.</p>";
  EXPECT_EQ(streamed(html, "far", 1024), "Far note.");
}

TEST(NoteText, RealNoteAfterDecoysIsFound) {
  std::string html;
  for (int i = 0; i < 100; ++i) html += "<p class=\"fn1\" title=\"fn1\">fn1 is cited here.</p>";
  html += "<p id=\"fn1\">The real note.</p>";
  EXPECT_EQ(streamed(html, "fn1", 512), "The real note.");
}

TEST(NoteText, UnclosedNoteStopsAtItsCapAndEndsInAnEllipsis) {
  note_text::Finder finder("open");
  std::string html = "<div id=\"open\">";
  while (html.size() < 4 * note_text::MAX_FRAGMENT) html += "<span class=\"calibre12\">word</span> ";
  size_t i = 0;
  constexpr size_t CHUNK = 1024;
  while (i < html.size() && finder.feed(html.data() + i, std::min(CHUNK, html.size() - i))) i += CHUNK;
  EXPECT_LE(finder.bufferedBytes(), note_text::Finder::WINDOW + note_text::MAX_FRAGMENT + CHUNK);
  const std::string text = finder.text();
  ASSERT_GE(text.size(), 3u);
  EXPECT_EQ(text.substr(text.size() - 3), "\xE2\x80\xA6");
  EXPECT_EQ(text.find('<'), std::string::npos);
}

TEST(NoteText, ParagraphsInANoteAreKept) {
  EXPECT_EQ(note_text::text("<aside id=\"n\"><p>First.</p><p>Second.</p></aside>", "n", 1200), "First.\n\nSecond.");
}

TEST(NoteText, ASelfClosingAnchorOpensItsParagraph) {
  EXPECT_EQ(note_text::text("<p>Before.</p><p><a id=\"x\"/>The note.</p><p>After.</p>", "x", 1200), "The note.");
}

TEST(NoteText, ACutNoteEndsOnAWholeCharacter) {
  // Tags that vanish as text fill the fragment, so it is cut at
  // MAX_FRAGMENT bytes, inside a two-byte character.
  const std::string open = "<aside id=\"n\">";
  size_t fill = (note_text::MAX_FRAGMENT - open.size() - 501) / 7;
  if ((note_text::MAX_FRAGMENT - open.size() - 7 * fill) % 2 == 0) --fill;
  std::string html = open;
  for (size_t i = 0; i < fill; ++i) html += "<b></b>";
  for (int i = 0; i < 500; ++i) html += "\xC3\xA9";
  html += "</aside>";
  const std::string text = note_text::text(html, "n", 1200);
  ASSERT_GE(text.size(), 3u);
  EXPECT_EQ(text.substr(text.size() - 3), "\xE2\x80\xA6");
  const auto before = static_cast<unsigned char>(text[text.size() - 4]);
  EXPECT_FALSE(before == 0xC3) << "a lead byte left before the ellipsis";
}

// dip-7cg.43: before the note turns up, only an id or name that could be the
// anchor is worth parsing the window for. A short anchor in the prose or a
// class in every chunk used to re-parse all 16 KB of it each time.
TEST(NoteText, DecoysInEveryChunkAreNotReparsed) {
  note_text::Finder finder("a");
  std::string chunk;
  while (chunk.size() < 1024) chunk += "<p class=\"a\" title=a>a cat sat at a cafe, a ha.</p>";
  for (int i = 0; i < 2048 && finder.feed(chunk.data(), chunk.size()); ++i) {
  }
  EXPECT_EQ(finder.text(), "");
  EXPECT_LE(finder.parses(), 2u);
}

TEST(NoteText, AnIdCutAcrossChunksIsStillFound) {
  const std::string html = "<p>Before.</p><p ID = \"fn\">The note.</p><p>After.</p>";
  for (size_t chunk = 1; chunk <= 16; ++chunk) EXPECT_EQ(streamed(html, "fn", chunk), "The note.") << chunk;
}

TEST(NoteText, ANameAttributeIsACandidateToo) { EXPECT_EQ(streamed("<p><a name='n2'></a>Two.</p>", "n2", 4), "Two."); }

TEST(NoteText, DeepNestingIsBounded) {
  // Untrusted HTML: thousands of unclosed inline tags before the note.
  std::string html;
  for (int i = 0; i < 5000; ++i) html += "<b>";
  html += "<p id=\"deep\">Deep note.</p>";
  EXPECT_EQ(note_text::text(html, "deep"), "Deep note.");
}
