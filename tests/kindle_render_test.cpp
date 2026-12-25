// Run against the firmware mirror after tools/build.py.
#include <cassert>
#include <cstdio>

#include "ScaledGlyph.h"
extern "C" {
#include "minibidi.h"
}

int main() {
  // In visual order AE is on the left. It joins a preceding Beh, but
  // keeps its own codepoint after Alef or when isolated.
  bidi_char input[] = {{0x06D5, 0x06D5, 1, 0}, {0x0628, 0x0628, 0, 0}};
  bidi_char shaped[2]{};
  do_shape(input, shaped, 2);
  assert(shaped[0].wc == 0xFEEA && shaped[1].wc == 0xFE91);
  input[1] = {0x0627, 0x0627, 0, 0};
  do_shape(input, shaped, 2);
  assert(shaped[0].wc == 0x06D5);
  do_shape(input, shaped, 1);
  assert(shaped[0].wc == 0x06D5);

  // At native size, preserve both grays. At four times the size,
  // sharpen them without moving the half-coverage outline.
  using scaledGlyph::upscaledLevel;
  assert(upscaledLevel(1 << 16, 256) == 1);
  assert(upscaledLevel(2 << 16, 256) == 2);
  assert(upscaledLevel(1 << 16, 1024) == 0);
  assert(upscaledLevel(2 << 16, 1024) == 3);
  assert(upscaledLevel((3 << 15) - 1, 1024) == 1);
  assert(upscaledLevel(3 << 15, 1024) == 2);
  std::puts("kindle_render_test passed");
}
