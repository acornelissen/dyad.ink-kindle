// Kindle: in-book search. Adapted from dyad.ink's
// src/dyadink/BookSearchActivity.cpp (revision f83c10ff); see the header for
// what differs. The scan rules and the text matching are dyad.ink's, copied
// unchanged (src/dyadink/BookSearch.h and, through tools/build.py
// MIRROR_ADDS, lib/Epub/Epub/PhraseMatcher and VisibleTextScanner).
//
// The chapter text is untrusted. Bounds: the phrase is at most
// PhraseMatcher::MAX_PHRASE codepoints, each hit's snippet is bounded by the
// matcher's context, hits stop at book_search::MAX_HITS, and the snippets go
// into one fixed arena whose fill is checked before each copy. Expat runs
// with XML_GE=0 (no entity expansion), as for the reader's own parser.

#include "KindleBookSearchActivity.h"

#include <Epub/PhraseMatcher.h>
#include <Epub/VisibleTextScanner.h>
#include <HalGPIO.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <utility>

#include "MappedInputManager.h"
#include "activities/RenderLock.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "dyadink/BookSearch.h"
#include "util/TaskWatchdog.h"

namespace fui = freeink::ui;

namespace {
// English only, like the port's other screens; dyad.ink's wording, the help
// lines rewritten for touch.
constexpr const char* kSearching = "Searching, chapter %d of %d";
constexpr const char* kTapToStop = "Tap anywhere to stop.";
constexpr const char* kFindMore = "Find more";
constexpr const char* kFindMoreHelp = "Looks further through the book, on from the last result.";
constexpr const char* kNewSearch = "New search";
constexpr const char* kNewSearchHelp = "Type another word or phrase.";
constexpr const char* kNothingFound = "Nothing found";
constexpr const char* kNothingHelp = "No page of this book has these words. Check the spelling, or try fewer words.";
constexpr const char* kFailedHelp = "Some chapters could not be read, so they were not searched.";
constexpr const char* kLimit = "Result limit reached";
constexpr const char* kSkipped = "Some chapters skipped";
constexpr const char* kLimitSkipped = "Limit reached. Chapters skipped";

// One hit. Its text is in the session's arena, NUL-terminated.
struct Result {
  uint32_t offset;  // visible-text offset in the chapter
  uint32_t text;    // where its snippet starts in the arena
  uint16_t spine;
  uint16_t labelStart;  // where the row's label starts in the snippet
  uint16_t matchStart;  // where the phrase sits in the snippet, in bytes
  uint16_t matchLength;
};

// The snippets of every hit of one search. A snippet is at most 276
// codepoints (PhraseMatcher's context), three bytes each in Chinese or
// Japanese text; a search that fills the arena sooner ends there.
constexpr size_t ARENA_BYTES = book_search::MAX_HITS * 840;

// The last search, kept while CrossPoint runs so opening Search again in the
// same book shows it.
struct Session {
  std::string bookPath;
  std::string phrase;
  std::unique_ptr<char[]> arena;
  size_t arenaUsed = 0;
  std::vector<Result> results;
  std::vector<std::pair<uint16_t, std::string>> chapters;  // titles, by spine
  book_search::Cursor cursor;
  int focus = 0;
  int failedChapters = 0;  // could not be read: not searched
  bool arenaFull = false;

  bool finished() const { return cursor.done() || arenaFull || results.size() >= book_search::MAX_HITS; }
  book_search::Notice notice() const { return book_search::notice(results.size(), arenaFull, failedChapters); }
  bool nothingFound() const { return results.empty() && notice() == book_search::Notice::None; }
};
Session session;

const char* snippetOf(const Result& result) { return session.arena.get() + result.text; }

const char* chapterOf(const Result& result) {
  for (const auto& chapter : session.chapters) {
    if (chapter.first == result.spine) return chapter.second.c_str();
  }
  return "";
}

// The chapter's title for the hits' second line, kept once per chapter.
void keepChapterTitle(const Epub& epub, const int spine) {
  for (const auto& chapter : session.chapters) {
    if (chapter.first == spine) return;
  }
  const int toc = epub.getTocIndexForSpineIndex(spine);
  session.chapters.emplace_back(static_cast<uint16_t>(spine), toc >= 0 ? epub.getTocItem(toc).title : std::string());
}

// A key held or a finger on the panel: either stops a scan.
bool anyInputDown(const MappedInputManager& input) {
  using Button = MappedInputManager::Button;
  float nx = 0, ny = 0;
  return input.isPressed(Button::Back) || input.isPressed(Button::Confirm) || input.isPressed(Button::Left) ||
         input.isPressed(Button::Right) || input.isPressed(Button::Up) || input.isPressed(Button::Down) ||
         gpio.isTouchHeldAt(nx, ny);
}

// Passes the chapter's text to the matcher and ends the scan on a key or a
// touch. The main loop does not run during a chapter, so the input is
// sampled here, on each chunk of the chapter.
class InputStopSink final : public VisibleTextSink {
 public:
  InputStopSink(textsearch::PhraseMatcher& matcher, const MappedInputManager& input) : matcher(matcher), input(input) {}
  void onVisibleText(const char* utf8, const size_t len, const uint32_t firstOffset) override {
    matcher.onVisibleText(utf8, len, firstOffset);
  }
  void onBlockBreak() override { matcher.onBlockBreak(); }
  bool wantsStop() const override {
    resetTaskWatchdogIfSubscribed();  // a chapter can be a whole text file
    if (!inputDown) {
      input.update(true);
      inputDown = anyInputDown(input);
    }
    return inputDown || matcher.wantsStop();
  }
  bool stoppedByInput() const { return inputDown; }

 private:
  textsearch::PhraseMatcher& matcher;
  const MappedInputManager& input;
  mutable bool inputDown = false;
};
}  // namespace

KindleBookSearchActivity::KindleBookSearchActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                   std::shared_ptr<Epub> epub, const int spineIndex,
                                                   const uint32_t visibleTextOffset)
    : UiListActivity("KindleBookSearch", renderer, mappedInput),
      epub(std::move(epub)),
      startSpine(spineIndex),
      startOffset(visibleTextOffset) {}

void KindleBookSearchActivity::onEnter() {
  UiListActivity::onEnter();
  RenderLock lock;
  if (epub && session.bookPath == epub->getPath() && !session.phrase.empty()) {
    // The last search in this book, at the hit last looked at.
    state = session.finished() ? State::Done : State::Paused;
    rebuildRows();
    nav.selected = std::clamp(session.focus, 0, std::max(0, listCount() - 1));
  } else {
    state = State::Asking;
    rebuildRows();
  }
}

const char* KindleBookSearchActivity::headerTitle() const {
  if (state == State::Asking) return tr(STR_SEARCH);
  if (state == State::Done && session.nothingFound()) return kNothingFound;
  switch (session.notice()) {
    case book_search::Notice::None:
      return tr(STR_SEARCH);
    case book_search::Notice::Limit:
      return kLimit;
    case book_search::Notice::Skipped:
      return kSkipped;
    case book_search::Notice::LimitAndSkipped:
      return kLimitSkipped;
  }
  return tr(STR_SEARCH);
}

KindleBookSearchActivity::Row KindleBookSearchActivity::rowAt(const int index) const {
  const int hits = static_cast<int>(session.results.size());
  if (index < hits) return Row::Hit;
  if (index == hits && state == State::Scanning) return Row::Searching;
  if (index == hits && state == State::Paused) return Row::FindMore;
  return Row::NewSearch;
}

void KindleBookSearchActivity::rebuildRows() {
  rowItems.clear();
  if (state == State::Asking) return;
  rowItems.reserve(session.results.size() + 2);
  for (const Result& result : session.results) {
    fui::ListItem item;
    item.label = snippetOf(result) + result.labelStart;
    item.subtitle = chapterOf(result);
    item.actionValue = static_cast<int16_t>(rowItems.size());
    rowItems.push_back(item);
  }
  if (state == State::Scanning || state == State::Paused) {
    fui::ListItem item;
    if (state == State::Scanning) {
      char text[64];
      snprintf(text, sizeof(text), kSearching, book_search::chapterNumberShown(session.cursor),
               std::max(1, session.cursor.spineCount));
      searchingLabel = text;
      item.label = searchingLabel.c_str();
      item.subtitle = kTapToStop;
    } else {
      item.label = kFindMore;
      item.subtitle = kFindMoreHelp;
    }
    item.actionValue = static_cast<int16_t>(rowItems.size());
    rowItems.push_back(item);
  }
  fui::ListItem again;
  again.label = kNewSearch;
  const bool ended = state == State::Done;
  again.subtitle = ended && session.failedChapters > 0 ? kFailedHelp
                   : ended && session.nothingFound()  ? kNothingHelp
                                                      : kNewSearchHelp;
  again.actionValue = static_cast<int16_t>(rowItems.size());
  rowItems.push_back(again);
  nav.selected = std::clamp(nav.selected.load(), 0, listCount() - 1);
}

void KindleBookSearchActivity::cancel() {
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
}

void KindleBookSearchActivity::onBackButton() {
  session.focus = nav.selected;
  cancel();
}

void KindleBookSearchActivity::askPhrase() {
  const std::string last = epub && session.bookPath == epub->getPath() ? session.phrase : std::string();
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_SEARCH), last,
                                                           textsearch::PhraseMatcher::MAX_PHRASE, InputType::Text);
  if (!keyboard) {
    LOG_ERR("SRCH", "OOM: search keyboard");
    cancel();
    return;
  }
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (!result.isCancelled) {
      startSearch(std::get<KeyboardResult>(result.data).text);
      return;
    }
    // Back from the keyboard: to the list, if there is one to go back to.
    if (state == State::Asking) {
      cancel();
    } else {
      requestUpdate();
    }
  });
}

void KindleBookSearchActivity::startSearch(const std::string& phrase) {
  std::vector<textsearch::Hit> none;
  if (!epub || !textsearch::PhraseMatcher(phrase, none, 1).valid()) {
    if (state == State::Asking) cancel();
    return;
  }
  RenderLock lock;  // the render task reads the rows and the hits
  rowItems.clear();
  if (!session.arena) session.arena.reset(new (std::nothrow) char[ARENA_BYTES]);
  if (!session.arena) {
    LOG_ERR("SRCH", "OOM: search results (%u bytes)", static_cast<unsigned>(ARENA_BYTES));
    session = Session{};
    lock.unlock();
    cancel();
    return;
  }
  session.bookPath = epub->getPath();
  session.phrase = phrase;
  session.arenaUsed = 0;
  session.results.clear();
  session.results.reserve(book_search::MAX_HITS);
  session.chapters.clear();
  session.cursor = book_search::Cursor{epub->getSpineItemsCount(), startSpine, startOffset};
  session.focus = 0;
  session.failedChapters = 0;
  session.arenaFull = false;
  nav.selected = 0;
  beginPage();
}

// beginPage(), stopScan() and rebuildRows() run with the render lock held.
void KindleBookSearchActivity::beginPage() {
  pageLimit = std::min(session.results.size() + book_search::PAGE_HITS, book_search::MAX_HITS);
  state = State::Scanning;
  armed = false;
  lastDrawMs = millis();
  rebuildRows();
  requestUpdate();
}

void KindleBookSearchActivity::stopScan() {
  state = session.finished() ? State::Done : State::Paused;
  rebuildRows();
  requestUpdate();
}

// One chapter of the scan: a blocking read of its text from the EPUB, ended
// early by the hit limit, a key or a touch.
void KindleBookSearchActivity::scanChapter() {
  book_search::Cursor& cursor = session.cursor;
  if (cursor.done() || session.results.size() >= pageLimit) {
    RenderLock lock;
    stopScan();
    return;
  }
  const int spine = cursor.spine();
  std::vector<textsearch::Hit> found;
  textsearch::PhraseMatcher matcher(session.phrase, found, pageLimit - session.results.size());
  matcher.beginChapter(cursor.minOffset(), cursor.endOffset());
  InputStopSink sink(matcher, mappedInput);
  bool read = false;
  {
    VisibleTextScanner scanner(sink);
    // An early stop (the hit limit, input) ends the read of the chapter too.
    read = epub->readItemContentsToStream(epub->getSpineItem(spine).href, scanner, 8192, /*allowEarlyStop=*/true);
    read = scanner.finish() && read;
  }
  matcher.endChapter();
  if (!read) LOG_ERR("SRCH", "Chapter %d could not be read to its end", spine);  // its hits so far still count

  RenderLock lock;   // the render task reads the rows and the hits
  rowItems.clear();  // they point at the chapter titles, which may move
  if (!read) session.failedChapters++;
  const size_t firstNew = session.results.size();
  if (!found.empty()) keepChapterTitle(*epub, spine);
  uint32_t lastTaken = 0;
  bool arenaFull = false;
  for (const textsearch::Hit& hit : found) {
    const size_t bytes = hit.snippet.size() + 1;
    if (session.arenaUsed + bytes > ARENA_BYTES) {
      arenaFull = true;
      break;
    }
    memcpy(session.arena.get() + session.arenaUsed, hit.snippet.c_str(), bytes);
    session.results.push_back({hit.offset, static_cast<uint32_t>(session.arenaUsed), static_cast<uint16_t>(spine),
                               static_cast<uint16_t>(book_search::rowLabelStart(hit.snippet, hit.matchStart)),
                               hit.matchStart, hit.matchLength});
    session.arenaUsed += bytes;
    lastTaken = hit.offset;
  }
  const bool taken = session.results.size() > firstNew;
  const bool full = session.results.size() >= pageLimit;
  if (arenaFull) {
    session.arenaFull = true;
  } else if (sink.stoppedByInput()) {
    // The chapter was cut short: the rest of it is still to do.
    if (taken) cursor.advance(true, lastTaken);
    swallowKeys = true;
  } else {
    cursor.advance(full, lastTaken);
  }

  if (arenaFull || sink.stoppedByInput() || full || cursor.done()) {
    // A page that began with "Find more" opens on its first new hit.
    if (taken && nav.selected >= static_cast<int>(firstNew)) nav.selected = static_cast<int>(firstNew);
    stopScan();
    return;
  }
  // Still scanning: show new hits at once, the chapter count now and then.
  rebuildRows();
  if (taken || millis() - lastDrawMs > 2000) {
    lastDrawMs = millis();
    requestUpdate();
  }
}

bool KindleBookSearchActivity::handleCustomInput() {
  if (state == State::Asking) {
    if (!asked) {
      asked = true;
      askPhrase();
    }
    return true;
  }
  const bool inputActive = anyInputDown(mappedInput) || gpio.wasAnyPressed() || gpio.wasAnyReleased() ||
                           gpio.wasTouchActivity();
  if (swallowKeys) {
    // The key or touch that stopped the scan does nothing else.
    if (inputActive) return true;
    swallowKeys = false;
  }
  if (state != State::Scanning) return false;
  if (!armed) {
    // Wait out the input that started the scan.
    if (inputActive) return true;
    armed = true;
  }
  if (inputActive) {
    // Input between two chapters.
    RenderLock lock;
    swallowKeys = true;
    stopScan();
    return true;
  }
  scanChapter();
  return true;
}

void KindleBookSearchActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  nav.selected = index;
  switch (rowAt(index)) {
    case Row::Hit: {
      ProgressChangeResult result{};
      result.spineIndex = session.results[index].spine;
      result.hasVisibleTextOffset = true;
      result.visibleTextOffset = session.results[index].offset;
      session.focus = index;
      setResult(std::move(result));
      finish();
      break;
    }
    case Row::Searching:
      break;  // the touch has already stopped it
    case Row::FindMore: {
      RenderLock lock;
      beginPage();
      break;
    }
    case Row::NewSearch:
      askPhrase();
      break;
  }
}

void KindleBookSearchActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(safe.y + metrics.topPadding + metrics.headerHeight),
      static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height)), static_cast<int16_t>(safe.x)});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  if (rowItems.empty()) return;  // the keyboard is about to open
  fui::ListProps props;
  props.items = rowItems.data();
  props.count = static_cast<uint16_t>(rowItems.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}
