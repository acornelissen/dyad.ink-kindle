#pragma once

// The reader's single-page turns, apart from the activity.
namespace page_turn {

// Whether a forward turn from `page` (0-based) stays in the chapter. While the
// section is still paginating, or holds a partial cache from a suspended build
// (its page count a watermark), the next page exists even if it is not laid out
// yet: renderBook() builds on to it.
constexpr bool forwardStaysInSection(const int page, const int pageCount, const bool morePagesFollow) {
  return page < pageCount - 1 || morePagesFollow;
}

// `page` clamped into a laid-out chapter of `pageCount` pages; an empty
// chapter is at its start, so a backward turn leaves it.
constexpr int clampToSection(const int page, const int pageCount) {
  return pageCount <= 0 || page < 0 ? 0 : (page >= pageCount ? pageCount - 1 : page);
}

}  // namespace page_turn
