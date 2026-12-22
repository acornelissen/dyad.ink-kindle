#pragma once

// dip-q1f.23: what the cover pet stands on, for the frame on show.
namespace pet_floor {

enum class Floor {
  LARGE_CLOCK,   // on top of the large clock's hours
  PROGRESS_BAR,  // on Book info's bar, as far as the reader has got
  BAND,          // on the clock band, or the display's bottom edge with none
};

// `barKnown`: Book info's bar as last drawn is known. A colophon on show has
// no bar (dip-q1f.33), whatever layout the deck is on.
constexpr Floor choose(const bool largeClock, const bool colophonShown, const bool bookInfo, const bool barKnown) {
  if (largeClock) return Floor::LARGE_CLOCK;
  if (colophonShown) return Floor::BAND;
  return bookInfo && barKnown ? Floor::PROGRESS_BAR : Floor::BAND;
}

}  // namespace pet_floor
