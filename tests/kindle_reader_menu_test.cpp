// Reader menu groups (src/KindleReaderMenu.h).
// g++ -std=c++17 -Isrc tests/kindle_reader_menu_test.cpp -o /tmp/krm && /tmp/krm

#include <cstdio>
#include <cstring>
#include <vector>

#include "KindleReaderMenu.h"

// The firmware's MenuAction names, plus one an upstream release might add.
enum class Action {
  SELECT_CHAPTER,
  FOOTNOTES,
  TEXT_SETTINGS,
  NIGHT_MODE,
  FRONTLIGHT,
  BLUETOOTH,
  GO_TO_PERCENT,
  AUTO_PAGE_TURN,
  ROTATE_SCREEN,
  BOOKMARKS,
  SAVE_CLIPPING,
  VIEW_CLIPPINGS,
  TOGGLE_BOOKMARK,
  SCREENSHOT,
  DISPLAY_QR,
  GO_HOME,
  SYNC,
  DELETE_CACHE,
  DICTIONARY,
  JUMP_BACK,
  SEARCH,
  NEW_UPSTREAM_ROW,
};

struct Item {
  Action action;
  int labelId;
  const char* heading = nullptr;
};

static int failures = 0;
static void check(bool ok, const char* what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++failures;
  }
}
static bool same(const char* a, const char* b) { return (!a && !b) || (a && b && std::strcmp(a, b) == 0); }

int main() {
  // The firmware's own order (buildMenuItems), every row present.
  std::vector<Item> items;
  for (Action a : {Action::SELECT_CHAPTER, Action::FOOTNOTES, Action::BOOKMARKS, Action::TOGGLE_BOOKMARK,
                   Action::SAVE_CLIPPING, Action::VIEW_CLIPPINGS, Action::NIGHT_MODE, Action::FRONTLIGHT,
                   Action::BLUETOOTH, Action::DICTIONARY, Action::ROTATE_SCREEN, Action::AUTO_PAGE_TURN,
                   Action::GO_TO_PERCENT, Action::SCREENSHOT, Action::DISPLAY_QR, Action::GO_HOME, Action::SYNC,
                   Action::DELETE_CACHE, Action::TEXT_SETTINGS, Action::NEW_UPSTREAM_ROW, Action::JUMP_BACK,
                   Action::SEARCH}) {
    items.push_back({a, static_cast<int>(a)});
  }
  const size_t before = items.size();
  kindle_reader_menu::arrange(items);
  check(items.size() == before, "no row lost or added");

  const Action want[] = {Action::GO_HOME,         Action::SELECT_CHAPTER, Action::SEARCH, Action::JUMP_BACK, Action::BOOKMARKS,
                         Action::FOOTNOTES,       Action::GO_TO_PERCENT,  Action::TOGGLE_BOOKMARK,
                         Action::SAVE_CLIPPING,   Action::VIEW_CLIPPINGS, Action::DICTIONARY,
                         Action::TEXT_SETTINGS,   Action::NIGHT_MODE,     Action::FRONTLIGHT,
                         Action::ROTATE_SCREEN,   Action::AUTO_PAGE_TURN, Action::SYNC,
                         Action::BLUETOOTH,       Action::SCREENSHOT,     Action::DISPLAY_QR,
                         Action::NEW_UPSTREAM_ROW, Action::DELETE_CACHE};
  bool order = items.size() == std::size(want);
  for (size_t i = 0; order && i < items.size(); ++i) order = items[i].action == want[i];
  check(order, "Go home first, then Go to, This page, Display, More; unknown before Delete book cache");
  check(items.front().labelId == static_cast<int>(Action::GO_HOME), "labels travel with their rows");

  const char* headings[std::size(want)] = {nullptr, "Go to", nullptr, nullptr, nullptr, nullptr, nullptr, "This page", nullptr,
                                           nullptr, nullptr, "Display", nullptr, nullptr, nullptr, nullptr,
                                           "More", nullptr, nullptr, nullptr, nullptr, nullptr};
  bool heads = true;
  for (size_t i = 0; heads && i < items.size(); ++i) heads = same(items[i].heading, headings[i]);
  check(heads, "one heading per group, on its first row; Go home has none");

  // A book with no bookmarks, footnotes or clippings, no sync: groups shrink;
  // More starts at the first row it has.
  std::vector<Item> small;
  for (Action a : {Action::SELECT_CHAPTER, Action::TOGGLE_BOOKMARK, Action::SAVE_CLIPPING, Action::ROTATE_SCREEN,
                   Action::GO_HOME, Action::DELETE_CACHE, Action::TEXT_SETTINGS}) {
    small.push_back({a, 0});
  }
  kindle_reader_menu::arrange(small);
  check(small.size() == 7 && small[0].action == Action::GO_HOME, "small: Go home first");
  check(small.back().action == Action::DELETE_CACHE && same(small.back().heading, "More"),
        "small: Delete book cache alone in More, with the heading");

  // An unknown row with no other More rows carries the heading.
  std::vector<Item> unknown = {{Action::NEW_UPSTREAM_ROW, 0}, {Action::DELETE_CACHE, 0}, {Action::GO_HOME, 0}};
  kindle_reader_menu::arrange(unknown);
  check(unknown[1].action == Action::NEW_UPSTREAM_ROW && same(unknown[1].heading, "More") &&
            unknown[2].action == Action::DELETE_CACHE && !unknown[2].heading,
        "unknown row opens More; Delete book cache follows without a second heading");

  check(kindle_reader_menu::opensScreen(Action::SELECT_CHAPTER), "contents opens a screen");
  check(!kindle_reader_menu::opensScreen(Action::NIGHT_MODE), "night mode is a toggle");
  check(!kindle_reader_menu::opensScreen(Action::GO_HOME), "Go home leaves, no chevron");
  check(!kindle_reader_menu::opensScreen(Action::DELETE_CACHE), "Delete book cache asks, no chevron");
  check(kindle_reader_menu::opensScreen(Action::SEARCH), "Search opens its screen");
  check(!kindle_reader_menu::opensScreen(Action::JUMP_BACK), "Back to previous place moves, no chevron");
  check(same(kindle_reader_menu::label(Action::JUMP_BACK, "x"), "Back to previous place"), "port row label");
  check(same(kindle_reader_menu::label(Action::GO_HOME, "Go home"), "Go home"), "firmware label kept");

  if (failures) return 1;
  std::printf("kindle_reader_menu: all passed\n");
  return 0;
}
