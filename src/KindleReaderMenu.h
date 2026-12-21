#pragma once
// Kindle: the reader menu in groups (docs/navigation-plan.md, step 6), from
// dyad.ink's src/dyadink/ReaderMenuGroups.h (dip-7cg.52) with the Kindle's
// order: Go home first, on its own, then Go to, This page, Display, More.
// tools/build.py calls arrange() at the end of the firmware's buildMenuItems,
// so the list menu and the toolbar's More panel share the order. A template
// over the menu's row type (`action`, `heading`), so
// tests/kindle_reader_menu_test.cpp runs it on a stand-in.

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <utility>
#include <vector>

namespace kindle_reader_menu {

// Sorts the rows into their groups and gives each group's first row the
// group's heading; a group with no rows on this book shows no heading. A row
// that no group names (new in an upstream release) goes into More, before
// Delete book cache, which stays last.
template <typename Item>
void arrange(std::vector<Item>& items) {
  using Action = decltype(Item::action);
  struct Group {
    const char* heading;
    const Action* actions;
    size_t count;
  };
  static constexpr Action TOP_ROWS[] = {Action::GO_HOME};
  static constexpr Action GO_TO_ROWS[] = {Action::SELECT_CHAPTER, Action::SEARCH, Action::JUMP_BACK,
                                          Action::BOOKMARKS, Action::FOOTNOTES, Action::GO_TO_PERCENT};
  static constexpr Action PAGE_ROWS[] = {Action::TOGGLE_BOOKMARK, Action::SAVE_CLIPPING, Action::VIEW_CLIPPINGS,
                                         Action::DICTIONARY};
  static constexpr Action DISPLAY_ROWS[] = {Action::TEXT_SETTINGS, Action::NIGHT_MODE, Action::FRONTLIGHT,
                                            Action::ROTATE_SCREEN, Action::AUTO_PAGE_TURN};
  static constexpr Action MORE_ROWS[] = {Action::SYNC, Action::BLUETOOTH, Action::SCREENSHOT, Action::DISPLAY_QR};
  static constexpr Action LAST_ROWS[] = {Action::DELETE_CACHE};
  static constexpr Group GROUPS[] = {
      {nullptr, TOP_ROWS, std::size(TOP_ROWS)},
      {"Go to", GO_TO_ROWS, std::size(GO_TO_ROWS)},
      {"This page", PAGE_ROWS, std::size(PAGE_ROWS)},
      {"Display", DISPLAY_ROWS, std::size(DISPLAY_ROWS)},
  };
  static constexpr Group MORE = {"More", MORE_ROWS, std::size(MORE_ROWS)};
  static constexpr Group LAST = {"More", LAST_ROWS, std::size(LAST_ROWS)};

  std::vector<Item> arranged;
  arranged.reserve(items.size());
  bool moreHeadingUsed = false;
  const auto place = [&](const Group& group) {
    const char* heading = group.heading;
    if (group.heading == MORE.heading && moreHeadingUsed) heading = nullptr;
    for (size_t k = 0; k < group.count; ++k) {
      for (const Item& item : items) {
        if (item.action != group.actions[k]) continue;
        arranged.push_back(item);
        arranged.back().heading = heading;
        if (heading == MORE.heading) moreHeadingUsed = true;
        heading = nullptr;  // the group's later rows sit under the same heading
      }
    }
  };
  for (const Group& group : GROUPS) place(group);
  place(MORE);
  // Rows no group names: into More, under its heading if it has none yet.
  const auto named = [](Action a) {
    for (const Group& g : GROUPS) {
      if (std::find(g.actions, g.actions + g.count, a) != g.actions + g.count) return true;
    }
    return std::find(std::begin(MORE_ROWS), std::end(MORE_ROWS), a) != std::end(MORE_ROWS) ||
           std::find(std::begin(LAST_ROWS), std::end(LAST_ROWS), a) != std::end(LAST_ROWS);
  };
  for (const Item& item : items) {
    if (named(item.action)) continue;
    arranged.push_back(item);
    arranged.back().heading = moreHeadingUsed ? nullptr : MORE.heading;
    moreHeadingUsed = true;
  }
  place(LAST);
  items = std::move(arranged);
}

// Rows the port adds (MenuAction values appended by tools/build.py) have no
// firmware string: their English label here, else the firmware's.
template <typename Action>
const char* label(Action a, const char* firmwareLabel) {
  if (a == Action::JUMP_BACK) return "Back to previous place";
  return firmwareLabel;
}

// Whether the reader has a place to go back to (set by the reader as each
// page shows, KindleReaderJumpBack.cpp; read when the menu is built).
inline bool& canGoBack() {
  static bool value = false;
  return value;
}

// Rows that open another screen end in "›" (U+203A), as in Settings.
template <typename Action>
bool opensScreen(Action a) {
  return a == Action::SELECT_CHAPTER || a == Action::BOOKMARKS || a == Action::FOOTNOTES ||
         a == Action::VIEW_CLIPPINGS || a == Action::TEXT_SETTINGS || a == Action::GO_TO_PERCENT ||
         a == Action::DICTIONARY || a == Action::DISPLAY_QR || a == Action::SAVE_CLIPPING || a == Action::SYNC ||
         a == Action::SEARCH;
}

}  // namespace kindle_reader_menu
