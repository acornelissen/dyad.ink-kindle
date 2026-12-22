#pragma once

#include "CoverText.h"
#include "LastLine.h"

namespace typography_sample {

// Bound both the temporary word list and the paragraph kept by the preview.
constexpr size_t MAX_WORDS = 48;
constexpr size_t MAX_BYTES = 240;

inline std::string paragraph(const std::vector<last_line::Word>& words) {
  return cover_text::tidy(last_line::joinWords(words), MAX_BYTES,
                          {cover_text::controlsAsSpace, cover_text::Spaces::Collapse, cover_text::Ellipsis::None});
}

}  // namespace typography_sample
