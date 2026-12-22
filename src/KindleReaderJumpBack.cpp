// Kindle: Back to previous place in the reader menu (docs/navigation-plan.md
// step 6). The rule is dyad.ink's, copied unchanged (src/dyadink/JumpBack.h,
// dyad.ink cb1a97f9, tests/dyadink/JumpBackTest.cpp); this is its reader
// glue, from dyad.ink's EpubReaderDyadink.cpp (noteShownForJumpBack and the
// BothPrev chord), without dyad.ink's spreads and reading records.
// tools/build.py declares these members in EpubReaderActivity.h and calls
// them from EpubReaderActivity.cpp.

#include <Logging.h>

#include "CrossPointSettings.h"
#include "KindleReaderMenu.h"
#include "activities/reader/EpubReaderActivity.h"

void kindleReaderPageShown(int spine, int page);  // KindleReaderExtras.cpp

// Under the render lock, for each page shown (pageCount 0: an empty chapter,
// which reading on passes through, never a jump).
void EpubReaderActivity::kindleNoteShownForJumpBack(const int pageCount) {
  const auto spec = SETTINGS.readerRenderSpec(buildViewportWidth, buildViewportHeight);
  // Every field the section cache checks: the clipping signature leaves out the indent.
  const uint32_t layout = readerRenderSpecSignature(spec) * 31u + spec.paragraphIndentSpaces;
  jump_back::Position shown{currentSpineIndex, section->currentPage, pageCount, layout,
                            !section->isBuilding() && !section->isPartial()};
  if (pageCount > 0 && currentPageVisibleOffset) shown.textOffset = *currentPageVisibleOffset;
  // Only that page: a render that never showed it, or a jump in between,
  // must not pass a real jump off as the reader's own move.
  const bool ownMove = shown.spine == kindleJumpBackRepositionedSpine &&
                       jump_back::isOwnMove(shown.page, kindleJumpBackRepositionedPage, false);
  kindleJumpBackRepositionedSpine = kindleJumpBackRepositionedPage = -1;
  if (ownMove) {
    kindleJumpBack.moved(shown);
  } else {
    kindleJumpBack.shown(shown);
  }
  kindle_reader_menu::canGoBack() = kindleJumpBack.canGoBack();
  if (pageCount > 0) kindleReaderPageShown(currentSpineIndex, section->currentPage);  // time left (step 10)
}

// The menu's "Back to previous place": the page shown before the last jump,
// found by its text in today's layout when that changed. Going back is a
// jump too, so the row then leads back again.
void EpubReaderActivity::kindleGoBack() {
  {
    RenderLock lock;  // the render task records the pages shown under it
    if (!kindleJumpBack.canGoBack()) return;
    const auto to = kindleJumpBack.back();
    LOG_DBG("ERS", "Back before the jump: spine %d, page %d", to.spine, to.page);
    // Back from a followed link: off the link stack too.
    if (footnoteDepth > 0 && savedPositions[footnoteDepth - 1].spineIndex == to.spine &&
        savedPositions[footnoteDepth - 1].pageNumber == to.page) {
      footnoteDepth--;
    }
    clearDeferredReposition();
    currentSpineIndex = to.spine;
    nextPageNumber = to.page;
    if (to.textOffset != UINT32_MAX) pendingOffsetJump = to.textOffset;
    section.reset();
  }
  requestUpdate();
}
