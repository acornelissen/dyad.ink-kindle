#pragma once

#include <cstdint>
#include <cstring>
#include <string>

#include "CoverFrame.h"
#include "Mix.h"

// dip-q1f.34: the typographic jacket, a cover frame made from a book's title
// and author for a book with no cover that decodes. Its top is a field of one
// bold 1-bit pattern, then a white gap and a solid rule; the type sits on white
// below (JacketType.h). The pattern's family, scale and phase come from the
// title, so a book always gets the same jacket and two books rarely match.
// Every feature, ink or white, is at least 4 px across: the display is dark
// (DSP-05) and loses fine detail. Rows are cover_frame rows: 1 = white.
namespace jacket {

constexpr int WIDTH = cover_frame::WIDTH;
constexpr int HEIGHT = cover_frame::HEIGHT;
constexpr int ROW_BYTES = cover_frame::ROW_BYTES;

// The jacket design, in the cached frame's name (cover_art::jacketPath). A
// cached jacket depends on: this file's pattern code and constants; the type
// layout in JacketType.h; the face list in CoverInfo.cpp's buildJacketFrame;
// the built-in Noto Sans data those faces draw with; and the band's and the
// pet's rows (ulp/clock_band.h, ulp/pet.h) through JacketType.h's
// TEXT_BOTTOM. Change any of them and bump DESIGN, so every book's jacket is
// made again; test/dyadink_jacket pins a checksum of the result, which catches
// changed patterns, layout and font metrics, but not changed glyph shapes or
// newly covered characters: bump by hand for those. It lives here,
// not beside TEXT_BOTTOM, because CoverArt.cpp builds in every env and ulp/
// is on the include path only for dyad.ink.
constexpr int DESIGN = 1;

constexpr int RULE_GAP = 6;   // white rows between the field and the rule
constexpr int RULE_ROWS = 8;  // the rule's thickness

// Spreads FNV-1a's bits, weak in short strings.
using hash_mix::mix;

// The title's seed: FNV-1a over the title with ASCII letters in lower case and
// whitespace runs as one space, trimmed, so case and spacing do not change it.
inline uint32_t seedOf(const std::string& title) {
  uint32_t h = 2166136261u;
  bool pendingSpace = false;
  bool started = false;
  for (const char c : title) {
    const auto u = static_cast<unsigned char>(c);
    if (u <= ' ') {
      pendingSpace = started;
      continue;
    }
    if (pendingSpace) {
      h = (h ^ ' ') * 16777619u;
      pendingSpace = false;
    }
    started = true;
    h = (h ^ ((u >= 'A' && u <= 'Z') ? u + 32 : u)) * 16777619u;
  }
  return mix(h);
}

enum class Family : uint8_t { Stripes, Chevrons, Dots, Arcs, Rings, Checks };
constexpr int FAMILY_COUNT = 6;

struct Pattern {
  Family family = Family::Stripes;
  int period = 16;  // repeat, tile or ring step, px
  int ink = 8;      // band width, or dot radius
  int variant = 0;  // the family's direction or form
  bool flip = false;
  bool inverse = false;  // white shapes on ink
  int phaseX = 0, phaseY = 0;
  int centreX = 0, centreY = 0;  // Rings; centreY from anchoredAt
  uint32_t tiles = 0;            // Arcs: each tile's turn
};

namespace detail {
constexpr int floorMod(const int a, const int m) { return ((a % m) + m) % m; }
constexpr int floorDiv(const int a, const int m) { return (a - floorMod(a, m)) / m; }

inline int isqrt(const uint32_t v) {
  uint32_t r = 0, bit = 1u << 30;
  uint32_t n = v;
  while (bit > n) bit >>= 2;
  while (bit) {
    if (n >= r + bit) {
      n -= r + bit;
      r = (r >> 1) + bit;
    } else {
      r >>= 1;
    }
    bit >>= 2;
  }
  return static_cast<int>(r);
}

template <int N>
int pick(const uint32_t random, const int (&choices)[N]) {
  return choices[random % N];
}
}  // namespace detail

// The pattern for a seed (seedOf).
inline Pattern choose(const uint32_t seed) {
  uint32_t state = seed;
  const auto next = [&state] {
    state += 0x9E3779B9u;
    return mix(state);
  };
  Pattern p;
  p.family = static_cast<Family>(next() % FAMILY_COUNT);
  p.phaseX = static_cast<int>(next() % 64);
  p.phaseY = static_cast<int>(next() % 64);
  switch (p.family) {
    case Family::Stripes:
      // Diagonal either way, or upright; ink half or five eighths of the repeat.
      p.period = detail::pick(next(), {16, 20, 24, 28, 32});
      p.ink = p.period * static_cast<int>(4 + next() % 2) / 8;
      p.variant = static_cast<int>(next() % 3);
      break;
    case Family::Chevrons:
      p.period = detail::pick(next(), {16, 20, 24});
      p.ink = p.period / 2;
      p.variant = detail::pick(next(), {16, 24, 32});  // half a zigzag's width
      p.flip = next() & 1;                             // pointing down
      break;
    case Family::Dots:
      p.period = detail::pick(next(), {18, 22, 26, 30});
      p.ink = (p.period * 3 + 5) / 10;           // radius
      p.variant = static_cast<int>(next() % 2);  // square grid or half-drop
      p.inverse = next() & 1;
      break;
    case Family::Arcs:
      // Truchet tiles: two quarter-circle bands per tile, turned by the tile's hash.
      p.period = detail::pick(next(), {32, 40, 48});
      p.ink = p.period / 4;
      p.tiles = next();
      p.inverse = next() & 1;
      break;
    case Family::Rings:
      // Squares, diamonds or circles round a point on the field's bottom edge.
      p.period = detail::pick(next(), {10, 12, 14, 16});
      p.variant = static_cast<int>(next() % 3);
      p.centreX = static_cast<int>(next() % WIDTH);
      p.phaseX = p.phaseY = 0;  // placed by its centre, on the field's bottom edge (anchoredAt)
      break;
    case Family::Checks:
      p.period = detail::pick(next(), {16, 20, 24, 28});
      p.variant = static_cast<int>(next() % 2);  // squares or diamonds
      break;
  }
  return p;
}

// The pattern fitted to a field of `fieldRows` rows: its bottom edge, above
// the rule, falls on a tile's edge, and rings rise from it, so that cut leaves
// whole shapes rather than slivers. Lines across it (stripes, chevrons) cross
// it as they cross the display's edges.
inline Pattern anchoredAt(Pattern p, const int fieldRows) {
  switch (p.family) {
    case Family::Dots:
    case Family::Arcs:
    case Family::Checks:
      p.phaseY = detail::floorMod(-fieldRows, p.period);
      break;
    case Family::Rings:
      p.centreY = fieldRows;
      break;
    case Family::Stripes:
    case Family::Chevrons:
      break;
  }
  return p;
}

// Whether pattern pixel (x, y) is ink.
inline bool inked(const Pattern& p, int x, int y) {
  using detail::floorDiv;
  using detail::floorMod;
  x += p.phaseX;
  y += p.phaseY;
  bool ink = false;
  switch (p.family) {
    case Family::Stripes: {
      const int s = p.variant == 0 ? x + y : p.variant == 1 ? x - y : x;
      ink = floorMod(s, p.period) < p.ink;
      break;
    }
    case Family::Chevrons: {
      const int w = p.variant;
      const int tri = floorMod(x, 2 * w) - w;
      const int fold = tri < 0 ? -tri : tri;
      ink = floorMod(y + (p.flip ? -fold : fold), p.period) < p.ink;
      break;
    }
    case Family::Dots: {
      const int row = floorDiv(y, p.period);
      const int shift = p.variant == 1 && (row & 1) ? p.period / 2 : 0;
      // Doubled coordinates put the dot's centre between pixels.
      const int dx = 2 * floorMod(x + shift, p.period) + 1 - p.period;
      const int dy = 2 * floorMod(y, p.period) + 1 - p.period;
      ink = dx * dx + dy * dy <= 4 * p.ink * p.ink;
      break;
    }
    case Family::Arcs: {
      const int t = p.period;
      const uint32_t tile = mix(p.tiles ^ (static_cast<uint32_t>(floorDiv(x, t)) * 0x9E3779B1u) ^
                                (static_cast<uint32_t>(floorDiv(y, t)) * 0x85EBCA77u));
      int u = 2 * floorMod(x, t) + 1;  // doubled, from the tile's top left
      const int v = 2 * floorMod(y, t) + 1;
      if (tile & 1) u = 2 * t - u;  // the other diagonal pair of corners
      // Distance from the nearer of corners (0, 0) and (t, t), doubled.
      const int far = 2 * t;
      const int d0 = u * u + v * v;
      const int d1 = (far - u) * (far - u) + (far - v) * (far - v);
      const int d = d0 < d1 ? d0 : d1;
      const int inner = t - p.ink, outer = t + p.ink;  // the band round radius t/2, doubled
      ink = d >= inner * inner && d <= outer * outer;
      break;
    }
    case Family::Rings: {
      const int dx = x - p.centreX, dy = y - p.centreY;
      const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
      // Diamonds scaled by 1/sqrt(2), so their rings are as wide as the others.
      const int d = p.variant == 0   ? (ax > ay ? ax : ay)
                    : p.variant == 1 ? (ax + ay) * 7 / 10
                                     : detail::isqrt(static_cast<uint32_t>(dx * dx + dy * dy));
      ink = (d / p.period) % 2 == 0;
      break;
    }
    case Family::Checks: {
      if (p.variant == 0) {
        ink = ((floorDiv(x, p.period) + floorDiv(y, p.period)) & 1) == 0;
      } else {
        // Diamonds round each lattice point, tip to tip, in doubled coordinates
        // so the tips are even.
        const int dx = 2 * floorMod(x, p.period) + 1 - p.period;
        const int dy = 2 * floorMod(y, p.period) + 1 - p.period;
        ink = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) < p.period;
      }
      break;
    }
  }
  return ink != p.inverse;
}

// Pattern row y, every column.
inline void patternRow(const Pattern& p, const int y, uint8_t out[ROW_BYTES]) {
  for (int b = 0; b < ROW_BYTES; ++b) {
    uint8_t v = 0;
    for (int bit = 0; bit < 8; ++bit) {
      if (!inked(p, b * 8 + bit, y)) v |= static_cast<uint8_t>(0x80u >> bit);
    }
    out[b] = v;
  }
}

// The jacket's art row y: the pattern (anchoredAt fieldRows) in rows
// [0, fieldRows), then RULE_GAP white rows and the rule. False below the
// rule, where the type is drawn. A field of HEIGHT rows is the pattern alone.
inline bool artRow(const Pattern& p, const int fieldRows, const int y, uint8_t out[ROW_BYTES]) {
  if (y < fieldRows) {
    patternRow(p, y, out);
    return true;
  }
  if (y < fieldRows + RULE_GAP) {
    std::memset(out, 0xFF, ROW_BYTES);
    return true;
  }
  if (y < fieldRows + RULE_GAP + RULE_ROWS) {
    std::memset(out, 0x00, ROW_BYTES);
    return true;
  }
  return false;
}

}  // namespace jacket
