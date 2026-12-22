// Kindle: the footnote popup's reader glue and screen (plan step 9; see
// KindleNoteActivity.h). tools/build.py declares kindleOpenNote in
// EpubReaderActivity.h and calls it where the reader would follow a footnote:
// the only footnote on the page, the "Links and footnotes" picker, a tap on
// a link. Another link, or a note that cannot be read, jumps as before.

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <Memory.h>
#include <Print.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "KindleNoteActivity.h"
#include "KindleTouch.h"
#include "MappedInputManager.h"
#include "activities/reader/EpubReaderActivity.h"
#include "dyadink/NoteText.h"
#include "fontIds.h"

namespace {

// Feeds a streamed chapter file to a note_text::Finder and stops the stream
// once the note is complete (from dyad.ink's NotesPanelActivity.cpp).
class FinderSink final : public Print {
 public:
  explicit FinderSink(note_text::Finder& finder) : finder(finder) {}
  size_t write(const uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, const size_t size) override {
    if (!more) return 0;  // readItemContentsToStream stops on a short write
    more = finder.feed(reinterpret_cast<const char*>(data), size);
    return size;
  }

 private:
  note_text::Finder& finder;
  bool more = true;
};

// The note's text, or "" when it is not in the book where the link says.
// Reads only the book's own spine item, at most note_text::Finder::MAX_SCAN
// bytes of it.
std::string readNote(const std::shared_ptr<Epub>& epub, const int currentSpine, const std::string& href) {
  const size_t hash = href.find('#');
  if (!epub || hash == std::string::npos || hash + 1 >= href.size()) return "";
  const int spine = hash == 0 ? currentSpine : epub->resolveHrefToSpineIndex(href);
  if (spine < 0 || spine >= epub->getSpineItemsCount()) return "";
  note_text::Finder finder(href.substr(hash + 1));
  FinderSink sink(finder);
  epub->readItemContentsToStream(epub->getSpineItem(spine).href, sink, 4096, true);
  return finder.text();
}

}  // namespace

bool EpubReaderActivity::kindleOpenNote(const std::string& href) {
  const auto entry = std::find_if(currentPageFootnotes.begin(), currentPageFootnotes.end(),
                                  [&](const FootnoteEntry& e) { return href == e.href; });
  if (entry == currentPageFootnotes.end()) return false;  // not a footnote: follow it
  std::string text = readNote(epub, currentSpineIndex, href);
  if (text.empty()) return false;  // not found: follow the link as before
  std::string heading = "Note";
  if (entry->number[0] != '\0') heading += std::string(" ") + entry->number;
  auto popup = makeUniqueNoThrow<KindleNoteActivity>(renderer, mappedInput, std::move(heading), std::move(text));
  if (!popup) return false;
  startActivityForResult(std::move(popup), [this, href](const ActivityResult& result) {
    if (!result.isCancelled) navigateToHref(href, true);
    requestUpdate();
  });
  return true;
}

// --- The popup ---

void KindleNoteActivity::onEnter() {
  Activity::onEnter();
  requestUpdate();
}

void KindleNoteActivity::close(const bool goToNote) {
  ActivityResult result;
  result.isCancelled = !goToNote;
  setResult(std::move(result));
  finish();
}

void KindleNoteActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    close(false);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    close(true);
    return;
  }
  int x = 0, y = 0;
  if (mappedInput.wasScreenTapped(x, y)) {
    if (goButton.contains(x, y)) {
      close(true);
    } else if (closeButton.contains(x, y) || !sheet.contains(x, y)) {
      close(false);
    }
  }
}

void KindleNoteActivity::render(RenderLock&&) {
  // Over the page the reader left in the buffer: no clear.
  const int screenW = renderer.getScreenWidth();
  const int screenH = renderer.getScreenHeight();
  const int margin = 16;
  const int pad = 20;
  const int border = 3;
  const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
  const int headH = renderer.getLineHeight(UI_12_FONT_ID);
  const int buttonH = std::max<int>(lineH * 2, kindle_touch::minTouchSize());  // at least 9 mm
  const int innerW = screenW - 2 * margin - 2 * pad;

  // Up to 55% of the screen for the text; each paragraph wrapped on its own.
  const int maxTextLines = std::max(3, (screenH * 55 / 100) / lineH);
  std::vector<std::string> lines;
  size_t at = 0;
  while (at <= text.size() && static_cast<int>(lines.size()) < maxTextLines) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string para = text.substr(at, end - at);
    at = end + 1;
    if (para.empty()) {
      if (!lines.empty() && !lines.back().empty()) lines.emplace_back();
      continue;
    }
    const int room = maxTextLines - static_cast<int>(lines.size());
    for (auto& l : renderer.wrappedText(UI_10_FONT_ID, para.c_str(), innerW, room)) lines.push_back(std::move(l));
  }
  // More text than fits: the last line says so (the whole note is a jump away).
  if (at <= text.size() && !lines.empty()) {
    lines.back() = renderer.truncatedText(UI_10_FONT_ID, (lines.back() + " \xE2\x80\xA6").c_str(), innerW);
  }
  while (!lines.empty() && lines.back().empty()) lines.pop_back();

  const int textH = static_cast<int>(lines.size()) * lineH;
  sheet.w = screenW - 2 * margin;
  sheet.h = pad + headH + pad / 2 + textH + pad + buttonH + pad;
  sheet.x = margin;
  // Above the reader's status bar, which stays readable.
  sheet.y = screenH - margin - 2 * lineH - sheet.h;

  renderer.fillRect(sheet.x, sheet.y, sheet.w, sheet.h, false);
  renderer.drawRect(sheet.x, sheet.y, sheet.w, sheet.h, border, true);
  int y = sheet.y + pad;
  const std::string head = renderer.truncatedText(UI_12_FONT_ID, heading.c_str(), innerW, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, sheet.x + pad, y, head.c_str(), true, EpdFontFamily::BOLD);
  y += headH + pad / 2;
  for (const auto& l : lines) {
    renderer.drawText(UI_10_FONT_ID, sheet.x + pad, y, l.c_str());
    y += lineH;
  }
  y += pad;

  // Two buttons side by side: "Go to note" filled (black, white text), "Close" outlined.
  const int gap = pad;
  const int bw = (innerW - gap) / 2;
  goButton = {sheet.x + pad, y, bw, buttonH};
  closeButton = {sheet.x + pad + bw + gap, y, bw, buttonH};
  const int textY = y + (buttonH - lineH) / 2;
  renderer.fillRect(goButton.x, goButton.y, goButton.w, goButton.h, true);
  const char* goLabel = "Go to note";
  renderer.drawText(UI_10_FONT_ID, goButton.x + (bw - renderer.getTextWidth(UI_10_FONT_ID, goLabel)) / 2, textY,
                    goLabel, false);
  renderer.drawRect(closeButton.x, closeButton.y, closeButton.w, closeButton.h, 2, true);
  const char* closeLabel = "Close";
  renderer.drawText(UI_10_FONT_ID, closeButton.x + (bw - renderer.getTextWidth(UI_10_FONT_ID, closeLabel)) / 2,
                    textY, closeLabel);

  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
