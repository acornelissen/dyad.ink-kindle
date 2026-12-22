// Hostile chapters for the footnote popup's extractor (dyad.ink NoteText,
// dyadink/src/dyadink/NoteText.cpp), fed as the reader feeds it: 4 KB chunks
// (src/KindleReaderNote.cpp). Book HTML is untrusted: every case must end
// quickly, keep the buffer bounded and return bounded text.
//   Build (CI and CLAUDE.md run the same):
//   g++ -std=c++17 -O1 -Idyadink/src -I<fw>/src -I<fw>/src/util -I<fw>/lib/Epub -I<fw>/lib/Utf8 \
//     tests/kindle_note_test.cpp dyadink/src/dyadink/NoteText.cpp <fw>/src/util/HtmlToPlainText.cpp \
//     <fw>/lib/Epub/Epub/htmlEntities.cpp -o /tmp/kno && /tmp/kno
#include <chrono>
#include <cstdio>
#include <string>

#include "dyadink/NoteText.h"

static int failures = 0;
static void expect(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

namespace {
constexpr size_t kChunk = 4096;  // as KindleReaderNote.cpp reads

struct Run {
  std::string text;
  size_t maxBuffered = 0;
  size_t parses = 0;
  double ms = 0;
};

Run feed(const std::string& anchor, const std::string& html) {
  Run r;
  note_text::Finder f(anchor);
  const auto t0 = std::chrono::steady_clock::now();
  for (size_t at = 0; at < html.size(); at += kChunk) {
    const bool more = f.feed(html.data() + at, std::min(kChunk, html.size() - at));
    r.maxBuffered = std::max(r.maxBuffered, f.bufferedBytes());
    if (!more) break;
  }
  r.text = f.text();
  r.parses = f.parses();
  r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::printf("  (%.1f ms, %zu parses, %zu bytes kept at most)\n", r.ms, r.parses, r.maxBuffered);
  return r;
}

std::string repeat(const std::string& s, size_t bytes) {
  std::string out;
  out.reserve(bytes + s.size());
  while (out.size() < bytes) out += s;
  return out;
}

constexpr size_t kBound = note_text::Finder::WINDOW + note_text::MAX_FRAGMENT + kChunk;
constexpr size_t kTextBound = note_text::MAX_CHARS + 3;  // + the ellipsis
}  // namespace

int main() {
  {
    const auto r = feed("n1", "<p>text <a href='#n1'>1</a></p><aside id=\"n1\"><p>The note.</p></aside>");
    expect(r.text == "The note.", "a plain note is found");
  }
  {
    // 4 MB of decoys: the anchor in text, classes and titles, never an id.
    const auto r = feed("n1", repeat("<span class=\"n1\" title='n1'>n1 n1</span>", 4u << 20));
    expect(r.text.empty(), "decoys only: no note");
    expect(r.maxBuffered <= kBound, "decoys: the buffer stays bounded");
    expect(r.ms < 2000, "decoys: done in under 2 s (host)");
  }
  {
    // Ids that look like the anchor at every turn, each closed: a parse each.
    const auto r = feed("n1", repeat("<b id=n1x></b><i id='n1' ", 4u << 20));
    expect(r.maxBuffered <= kBound, "near-miss ids: the buffer stays bounded");
    expect(r.ms < 2000, "near-miss ids: done in under 2 s (host)");
  }
  {
    // An unclosed quote right after the anchor's id: the tag never ends.
    const auto r = feed("n1", "<div id=\"n1\" title=\"" + repeat("x", 3u << 20));
    expect(r.maxBuffered <= kBound, "unclosed quote: the buffer stays bounded");
    expect(r.text.size() <= kTextBound, "unclosed quote: bounded text");
    expect(r.ms < 2000, "unclosed quote: done in under 2 s (host)");
  }
  {
    // 50 000 unclosed tags, then the note, which never closes either.
    const auto r = feed("n1", repeat("<span>", 300000) + "<p id=n1>" + repeat("word ", 1u << 20));
    expect(r.maxBuffered <= kBound, "deep nesting, endless note: the buffer stays bounded");
    expect(!r.text.empty() && r.text.size() <= kTextBound, "endless note: cut to the text bound");
    expect(r.ms < 2000, "deep nesting: done in under 2 s (host)");
  }
  {
    // A note made of markup only, then entities that expand.
    const auto r = feed("n1", "<p id=n1>" + repeat("<b></b>&amp;&#x1F600;", 7000) + "</p>");
    expect(r.text.size() <= kTextBound, "entity-heavy note: bounded text");
  }
  {
    // The anchor split across a chunk boundary.
    std::string html = repeat(" ", kChunk - 6) + "<p id=\"note-7\">Split.</p>";
    const auto r = feed("note-7", html);
    expect(r.text == "Split.", "an id split across chunks is found");
  }
  {
    // Past MAX_SCAN the rest of the chapter is not read.
    const auto r = feed("n1", repeat(" ", note_text::Finder::MAX_SCAN + kChunk) + "<p id=n1>Late.</p>");
    expect(r.text.empty(), "a note past 2 MB is not looked for");
  }
  {
    const auto r = feed("", "<p id=\"\">Empty anchor.</p>");
    expect(r.text.empty(), "an empty anchor finds nothing");
  }
  {
    // Bytes that are not UTF-8 pass through but stay bounded.
    std::string junk;
    for (int i = 0; i < 5000; ++i) junk += static_cast<char>(0x80 + (i % 0x7F));
    const auto r = feed("n1", "<p id=n1>" + junk + "</p>");
    expect(r.text.size() <= kTextBound, "non-UTF-8 note: bounded text");
  }
  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  return failures ? 1 : 0;
}
