#pragma once

#include <cstdint>
#include <cstdlib>

// dip-q1f.16: the way back to where the reader was before a jump (the
// contents, a link, a bookmark, a search, a chapter skip). Any move from the
// page shown to the next that is not reading on is a jump: so going back is a
// jump too, and pressing again returns.
namespace jump_back {

constexpr int MAX_TURN = 2;  // pages a spread turns

struct Position {
  int spine = -1;
  int page = -1;
  int pageCount = 0;     // the chapter's pages, as laid out when shown
  uint32_t layout = 0;   // the layout's signature: a new one re-numbers the pages
  bool complete = true;  // laid out to its end, so pageCount is the chapter's
  // Where the page's text starts in the chapter, when known: going back finds
  // the same text in a layout made since (a new font size).
  uint32_t textOffset = UINT32_MAX;
  bool valid() const { return spine >= 0 && page >= 0; }
};

inline bool isJump(const Position& from, const Position& to) {
  if (!from.valid() || !to.valid()) return false;
  if (to.spine == from.spine) {
    // A chapter laid out again (a new font size) moves the page numbers, not
    // the place. One still being laid out only adds pages.
    if (to.layout != from.layout) return false;
    return std::abs(to.page - from.page) > MAX_TURN;
  }
  // Reading on from a chapter's end into the next, or back from its start.
  // Page turns stay in a chapter until it is laid out to its end.
  if (to.spine == from.spine + 1) {
    return !(from.complete && from.page >= from.pageCount - MAX_TURN && to.page < MAX_TURN);
  }
  // Back from a chapter's start: a page turn lays the chapter before out to
  // its end first, so landing anywhere else in it is a jump.
  if (to.spine == from.spine - 1) {
    return !(to.complete && from.page < MAX_TURN && to.page >= to.pageCount - MAX_TURN);
  }
  return true;
}

// Whether the page shown is the one the reader moved itself to (after a
// re-layout): whole spreads show it from its spread's left page.
constexpr bool isOwnMove(const int shownPage, const int movedTo, const bool wholeSpreads) {
  return movedTo >= 0 && (shownPage == movedTo || (wholeSpreads && shownPage == movedTo - movedTo % 2));
}

class Tracker {
 public:
  // Each page shown, as it is shown.
  void shown(const Position& p) {
    if (isJump(last, p)) before = last;
    last = p;
  }
  // A move the reader made itself (finding its place after a re-layout).
  void moved(const Position& p) { last = p; }
  bool canGoBack() const { return before.valid(); }
  // Where the last jump left from.
  Position back() const { return before; }

 private:
  Position last;
  Position before;
};

}  // namespace jump_back
