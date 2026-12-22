#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// dip-2hi.12: text for the cover display is cleaned of control characters,
// has its spaces tidied and is cut to a byte cap on a character boundary. The
// cover features differ in the details, so each passes its rules.
namespace cover_text {

constexpr char ELLIPSIS[] = "\xE2\x80\xA6";

// What a byte becomes.
enum class Byte : uint8_t { Keep, Space, Drop };

// How the spaces that result are tidied.
enum class Spaces : uint8_t {
  Keep,      // as they are
  Trim,      // ends trimmed
  Collapse,  // ends trimmed, each run one space
};

using Classify = Byte (*)(unsigned char);

// Every control character and the space: a space.
inline Byte controlsAsSpace(const unsigned char c) { return c <= 0x20 || c == 0x7F ? Byte::Space : Byte::Keep; }

// Whether a cut text ends in an ellipsis, on top of the cap.
enum class Ellipsis : uint8_t { None, Add };

struct Rules {
  Classify classify;
  Spaces spaces;
  Ellipsis ellipsis;
};

// Cuts `text` to at most `bytes`, backing off to the start of a character so
// no part of one is left at the end.
inline void cutOnCharacter(std::string& text, const size_t bytes) {
  if (text.size() <= bytes) return;
  size_t cut = bytes;
  while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
  text.resize(cut);
}

// `text` by `rules`, cut to `maxBytes`. It keeps at most `maxBytes` + 1 bytes
// of it, and the string it returns is allocated once.
inline std::string tidy(const std::string_view text, const size_t maxBytes, const Rules& rules) {
  const bool trims = rules.spaces != Spaces::Keep;
  const bool adds = rules.ellipsis == Ellipsis::Add;
  std::string out;
  out.reserve(text.size() > maxBytes ? maxBytes + 1 + (adds ? sizeof(ELLIPSIS) - 1 : 0) : text.size());
  size_t pending = 0;  // spaces seen since the last kept byte, when trimming
  for (const char c : text) {
    const Byte kind = rules.classify(static_cast<unsigned char>(c));
    if (kind == Byte::Drop) continue;
    const bool space = kind == Byte::Space || c == ' ';
    if (trims && space) {
      if (!out.empty()) pending = rules.spaces == Spaces::Collapse ? 1 : pending + 1;
      continue;
    }
    if (pending > 0) {
      // A byte follows: the spaces stay, as far as the cap and one byte over.
      const size_t room = maxBytes + 1 - (out.size() < maxBytes + 1 ? out.size() : maxBytes + 1);
      out.append(pending < room ? pending : room, ' ');
      pending = 0;
      if (out.size() > maxBytes) break;
    }
    out.push_back(kind == Byte::Space ? ' ' : c);
    if (out.size() > maxBytes) break;
  }
  if (out.size() <= maxBytes) return out;
  cutOnCharacter(out, maxBytes);
  if (trims) {
    while (!out.empty() && out.back() == ' ') out.pop_back();
  }
  if (adds) out += ELLIPSIS;
  return out;
}

}  // namespace cover_text
