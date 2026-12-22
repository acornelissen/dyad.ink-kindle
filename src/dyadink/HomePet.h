#pragma once

#include <cstdint>

#include "pet.h"

class GfxRenderer;

// dip-q1f.23: the cover pet on the home screen too. Each visit home it stands
// somewhere new, on a ledge the screen offers (a rule, the space above the
// button hints), doing what it is doing on the cover at that minute.
namespace home_pet {

constexpr int SCALE = 2;  // as on the cover display: about 5 mm tall on a panel
constexpr int WIDTH = PET_COLS * SCALE;
constexpr int HEIGHT = PET_ROWS * SCALE;

// Somewhere the pet could stand: the row under its feet and the columns it
// may stand between, with nothing drawn in the HEIGHT rows above them.
struct Ledge {
  int y;
  int left;
  int right;
};

struct Spot {
  bool found;
  int x;  // the sprite's left column
  int y;  // the row under its feet
  bool flip;
};

// One of `count` ledges wide enough for the pet, and a place along it, both
// picked by `seed`; none found when no ledge is wide enough.
inline Spot pick(const Ledge* ledges, const int count, const uint32_t seed) {
  int wide = 0;
  for (int i = 0; i < count; ++i) wide += ledges[i].right - ledges[i].left >= WIDTH;
  if (wide == 0) return Spot{false, 0, 0, false};
  int nth = static_cast<int>(seed % static_cast<uint32_t>(wide));
  for (int i = 0; i < count; ++i) {
    const Ledge& l = ledges[i];
    if (l.right - l.left < WIDTH || nth-- > 0) continue;
    const uint32_t room = static_cast<uint32_t>(l.right - l.left - WIDTH) + 1;
    return Spot{true, l.left + static_cast<int>((seed >> 8) % room), l.y, ((seed >> 24) & 1) != 0};
  }
  return Spot{false, 0, 0, false};
}

// The pose of `character` (PET_*) now, as the cover shows it: its mood from
// the SD card, its hours from the clock. A walk is shown standing still.
int frameNow(int character);

// The pet's name, for the home's row that opens its card.
const char* name(int character);

// Draws `character` in `frame` at `spot` (found).
void draw(const GfxRenderer& renderer, const Spot& spot, int character, int frame);

}  // namespace home_pet
