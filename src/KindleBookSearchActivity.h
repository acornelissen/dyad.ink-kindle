#pragma once

#include <Epub.h>
#include <GfxRenderer.h>

#include <memory>
#include <string>
#include <vector>

#include "activities/UiListActivity.h"

class MappedInputManager;

// Kindle: searching inside the open book, from the reader menu's Go to group
// (docs/navigation-plan.md step 6). Adapted from dyad.ink's
// src/dyadink/BookSearchActivity.h/.cpp (revision f83c10ff): the same scan
// (src/dyadink/BookSearch.h, PhraseMatcher, VisibleTextScanner, copied
// unchanged), one list instead of dyad.ink's two panels, the help in each
// row's second line, and a finger on the panel as well as a key stops a
// scan. The keyboard takes a word or a phrase; the hits list as the scan
// finds them, from the reader's place onward. A hit finishes with a
// ProgressChangeResult for the reader; Back cancels. The last search is kept
// while CrossPoint runs, so opening Search again in the same book shows it.
class KindleBookSearchActivity final : public UiListActivity {
 public:
  // `spineIndex` and `visibleTextOffset`: the reader's place, where the scan starts.
  KindleBookSearchActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::shared_ptr<Epub> epub,
                           int spineIndex, uint32_t visibleTextOffset);

  void onEnter() override;

 private:
  enum class State : uint8_t { Asking, Scanning, Paused, Done };
  // The rows after the hits.
  enum class Row : uint8_t { Hit, Searching, FindMore, NewSearch };

  int listCount() const override { return static_cast<int>(rowItems.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override;
  bool handleCustomInput() override;
  void onBackButton() override;
  // No idle wait between the chapters of a scan.
  bool skipLoopDelay() override { return state == State::Scanning; }

  Row rowAt(int index) const;
  void askPhrase();
  void startSearch(const std::string& phrase);
  void beginPage();
  void scanChapter();
  void stopScan();
  void rebuildRows();
  void cancel();

  std::shared_ptr<Epub> epub;
  int startSpine;
  uint32_t startOffset;
  State state = State::Asking;
  bool asked = false;        // the keyboard has been opened for State::Asking
  bool armed = false;        // the input that started the scan is over, so input now stops it
  bool swallowKeys = false;  // the key or finger that stopped the scan is still down
  size_t pageLimit = 0;      // hits at which this scan pauses
  unsigned long lastDrawMs = 0;
  std::string searchingLabel;
  std::vector<freeink::ui::ListItem> rowItems;
};
