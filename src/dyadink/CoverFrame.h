#pragma once

#include <cstdint>
#include <functional>

// FW-06: a book cover as the Sharp cover display's frame. The cover is scaled
// to 336x536, fit (letterboxed in white) or fill (centre-cropped), with a box
// filter, then dithered to 1-bit by Floyd-Steinberg error diffusion. Rows are
// packed as the Sharp takes its lines: 42 bytes, leftmost pixel in the MSB,
// 1 = white.
namespace cover_frame {

constexpr int WIDTH = 336;
constexpr int HEIGHT = 536;
constexpr int ROW_BYTES = WIDTH / 8;
constexpr uint32_t FRAME_BYTES = static_cast<uint32_t>(ROW_BYTES) * HEIGHT;

enum class Fit : uint8_t { Fit, Fill };

// Fills gray[0..srcW) with source row y's luminance (0 black, 255 white), top
// row first. Returns false on a read error.
using RowSource = std::function<bool(int y, uint8_t* gray)>;
// Takes output row y (0..HEIGHT), ROW_BYTES long. Returns false to stop.
using RowSink = std::function<bool(int y, const uint8_t* row)>;

// False when the source size is unusable, memory runs out, or a source read or
// the sink fails.
bool render(int srcWidth, int srcHeight, Fit fit, const RowSource& source, const RowSink& sink);

}  // namespace cover_frame
