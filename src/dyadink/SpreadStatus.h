#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdio>

// dip-7cg.30: the reader's status bar split across a spread like a printed
// book's running heads. Panel A carries its page number at its outer (left)
// corner, the book title and the battery by the hinge; panel B the clock by the
// hinge, the chapter title, and the page count and book % at its outer (right)
// corner. The progress bar runs as one bar across both panels.
namespace spread_status {

enum class Side { Left, Right };  // panel A, panel B

constexpr int EDGE_WIDTH = 3;
constexpr int EDGE_HEIGHT = 16;

// Both landscape pages have an outside right edge. In portrait the hinge
// separates them, even when one of the panels is showing companion content.
constexpr Side edgeSide(const bool portraitPair, const bool panelB, const bool mirrored) {
  return !portraitPair || panelB != mirrored ? Side::Right : Side::Left;
}

// Position within the text viewport, with the final page at the very bottom.
constexpr int edgeOffset(const int page, const int count, const int height) {
  const int travel = std::max(0, height - EDGE_HEIGHT);
  return count <= 1 ? travel : (std::clamp(page, 1, count) - 1) * travel / (count - 1);
}

// Panel `side`'s share of one progress bar across the spread, `panelWidth`
// wide on each panel: panel A fills first, then panel B.
constexpr int barFill(const Side side, const int percent, const int panelWidth) {
  const int filled = 2 * panelWidth * std::clamp(percent, 0, 100) / 100;
  return side == Side::Left ? std::min(filled, panelWidth) : std::max(0, filled - panelWidth);
}

// The text at the panel's outer corner: panel A's page alone; panel B's page
// with the chapter's length, so it shows once, then the book's %. Empty when
// the settings show neither.
inline void folio(char* out, const size_t size, const Side side, const int page, const int pageCount, const int percent,
                  const bool showPageCount, const bool showPercent) {
  if (side == Side::Left) {
    if (showPageCount) {
      snprintf(out, size, "%d", page);
    } else if (size > 0) {
      out[0] = '\0';
    }
    return;
  }
  if (showPageCount && showPercent) {
    snprintf(out, size, "%d/%d  %d%%", page, pageCount, percent);
  } else if (showPageCount) {
    snprintf(out, size, "%d/%d", page, pageCount);
  } else if (showPercent) {
    snprintf(out, size, "%d%%", percent);
  } else if (size > 0) {
    out[0] = '\0';
  }
}

}  // namespace spread_status
