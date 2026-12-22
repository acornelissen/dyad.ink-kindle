#include "NoteText.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <utility>
#include <vector>

#include "util/HtmlToPlainText.h"

namespace note_text {

namespace {

struct Tag {
  size_t start = 0;  // the '<'
  size_t end = 0;    // one past the '>'
  std::string name;  // lower case
  bool closing = false;
  bool selfClosing = false;
  bool namesAnchor = false;  // its id or name attribute is the anchor
};

bool nameChar(const char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == ':' || c == '-'; }

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](const char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
  return s;
}

bool isVoid(const std::string& name) {
  static const char* const VOID[] = {"area",  "base", "br",   "col",   "embed",  "hr",    "img",
                                     "input", "link", "meta", "param", "source", "track", "wbr"};
  return std::any_of(std::begin(VOID), std::end(VOID), [&](const char* v) { return name == v; });
}

bool isInline(const std::string& name) {
  static const char* const INLINE[] = {"a",     "abbr", "b",      "bdi", "bdo",   "cite", "code", "dfn",
                                       "em",    "font", "i",      "kbd", "label", "mark", "q",    "s",
                                       "small", "span", "strong", "sub", "sup",   "time", "u",    "var"};
  return std::any_of(std::begin(INLINE), std::end(INLINE), [&](const char* v) { return name == v; });
}

// Parses the tag at html[pos] == '<'. Comments, doctypes and processing
// instructions come back with an empty name. False when the tag is cut off.
bool parseTag(const std::string& html, const size_t pos, const std::string& anchor, Tag& tag) {
  tag = Tag{};
  tag.start = pos;
  if (html.compare(pos, 4, "<!--") == 0) {
    const size_t close = html.find("-->", pos + 4);
    if (close == std::string::npos) return false;
    tag.end = close + 3;
    return true;
  }
  size_t i = pos + 1;
  if (i < html.size() && (html[i] == '!' || html[i] == '?')) {
    const size_t close = html.find('>', i);
    if (close == std::string::npos) return false;
    tag.end = close + 1;
    return true;
  }
  if (i < html.size() && html[i] == '/') {
    tag.closing = true;
    ++i;
  }
  const size_t nameStart = i;
  while (i < html.size() && nameChar(html[i])) ++i;
  tag.name = lower(html.substr(nameStart, i - nameStart));
  // Attributes, with quoted values that may hold '>'.
  while (i < html.size() && html[i] != '>') {
    if (html[i] == '/' && i + 1 < html.size() && html[i + 1] == '>') {
      tag.selfClosing = true;
      ++i;
      continue;
    }
    if (!nameChar(html[i])) {
      ++i;
      continue;
    }
    const size_t attrStart = i;
    while (i < html.size() && nameChar(html[i])) ++i;
    const std::string attr = lower(html.substr(attrStart, i - attrStart));
    while (i < html.size() && std::isspace(static_cast<unsigned char>(html[i]))) ++i;
    if (i >= html.size() || html[i] != '=') continue;
    ++i;
    while (i < html.size() && std::isspace(static_cast<unsigned char>(html[i]))) ++i;
    if (i >= html.size()) return false;
    size_t valueStart, valueEnd;
    if (html[i] == '"' || html[i] == '\'') {
      const char quote = html[i];
      valueStart = i + 1;
      valueEnd = html.find(quote, valueStart);
      if (valueEnd == std::string::npos) return false;
      i = valueEnd + 1;
    } else {
      valueStart = i;
      while (i < html.size() && !std::isspace(static_cast<unsigned char>(html[i])) && html[i] != '>') ++i;
      valueEnd = i;
    }
    if ((attr == "id" || attr == "name") && !tag.closing && valueEnd - valueStart == anchor.size() &&
        html.compare(valueStart, anchor.size(), anchor) == 0) {
      tag.namesAnchor = true;
    }
  }
  if (i >= html.size()) return false;
  tag.end = i + 1;
  return true;
}

// Whether the anchor at html[at] could be an id or name attribute's whole
// value: `id` or `name` (any case), '=' with optional spaces and quote before
// it, and a quote, space, '/' or '>' after. Text, classes and titles are not.
bool idOrNameValueAt(const std::string& html, const size_t at, const std::string& anchor) {
  const size_t after = at + anchor.size();
  if (after < html.size()) {
    const char c = html[after];
    if (c != '"' && c != '\'' && c != '/' && c != '>' && !std::isspace(static_cast<unsigned char>(c))) return false;
  }
  size_t i = at;
  if (i > 0 && (html[i - 1] == '"' || html[i - 1] == '\'')) --i;
  while (i > 0 && std::isspace(static_cast<unsigned char>(html[i - 1]))) --i;
  if (i == 0 || html[i - 1] != '=') return false;
  --i;
  while (i > 0 && std::isspace(static_cast<unsigned char>(html[i - 1]))) --i;
  const size_t nameEnd = i;
  while (i > 0 && nameChar(html[i - 1])) --i;
  const std::string attr = lower(html.substr(i, nameEnd - i));
  return attr == "id" || attr == "name";
}

struct Span {
  size_t start = std::string::npos;
  size_t end = std::string::npos;
  bool complete = false;  // the element's closing tag was found
};

// Where the note sits in `html`.
Span locate(const std::string& html, const std::string& anchor) {
  Span span;
  if (anchor.empty()) return span;
  struct Open {
    std::string name;
    size_t start;
  };
  // Elements open at this point, as far as the text shows. Capped: thousands
  // of unclosed tags in hostile HTML drop the outermost (dip-7cg.43).
  constexpr size_t MAX_OPEN = 256;
  std::vector<Open> open;
  std::string target;
  Tag tag;
  for (size_t pos = html.find('<'); pos != std::string::npos; pos = html.find('<', pos + 1)) {
    if (!parseTag(html, pos, anchor, tag)) return span;
    pos = tag.end - 1;
    if (tag.name.empty()) continue;
    if (tag.namesAnchor) {
      if (!isInline(tag.name) || open.empty()) {
        span.start = tag.start;
        target = tag.name;
        if (tag.selfClosing || isVoid(tag.name)) {
          span.end = tag.end;
          span.complete = true;
          return span;
        }
      } else {
        // An inline anchor stands for the block it opens: its nearest
        // enclosing block element, or the outermost open inline one.
        const auto block = std::find_if(open.rbegin(), open.rend(), [](const Open& o) { return !isInline(o.name); });
        const Open& owner = block != open.rend() ? *block : open.front();
        span.start = owner.start;
        target = owner.name;
      }
      break;
    }
    if (tag.closing) {
      const auto match = std::find_if(open.rbegin(), open.rend(), [&](const Open& o) { return o.name == tag.name; });
      if (match != open.rend()) open.erase(std::next(match).base(), open.end());
    } else if (!tag.selfClosing && !isVoid(tag.name)) {
      if (open.size() == MAX_OPEN) open.erase(open.begin());
      open.push_back({tag.name, tag.start});
    }
  }
  if (span.start == std::string::npos) return span;
  // The element's matching close: same-name elements inside it nest.
  int level = 1;
  for (size_t p = html.find('<', span.start + 1); p != std::string::npos; p = html.find('<', p + 1)) {
    if (!parseTag(html, p, anchor, tag)) break;
    p = tag.end - 1;
    if (tag.name != target || tag.selfClosing) continue;
    level += tag.closing ? -1 : 1;
    if (level == 0) {
      span.end = tag.end;
      span.complete = true;
      return span;
    }
  }
  span.end = html.size();
  return span;
}

std::string trimLines(const std::string& s) {
  std::string out;
  size_t blank = 0;
  size_t pos = 0;
  while (pos <= s.size()) {
    size_t nl = s.find('\n', pos);
    if (nl == std::string::npos) nl = s.size();
    size_t a = pos, b = nl;
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    if (a == b) {
      ++blank;
    } else {
      if (!out.empty()) out += blank > 0 ? "\n\n" : "\n";
      out.append(s, a, b - a);
      blank = 0;
    }
    pos = nl + 1;
  }
  return out;
}

}  // namespace

namespace {
// The note's HTML, and whether it was cut short (its close never came, or it
// ran past MAX_FRAGMENT), in which case any half tag at the end is dropped.
std::string noteHtml(const std::string& html, const std::string& anchor, bool& cut) {
  const Span span = locate(html, anchor);
  cut = false;
  if (span.start == std::string::npos) return std::string();
  std::string out = html.substr(span.start, std::min(span.end - span.start, MAX_FRAGMENT));
  if (!span.complete || span.end - span.start > MAX_FRAGMENT) {
    cut = true;
    const size_t open = out.rfind('<');
    if (open != std::string::npos && out.find('>', open) == std::string::npos) out.resize(open);
  }
  return out;
}

std::string withEllipsis(std::string s) {
  // A cut can fall inside a character: drop its first bytes.
  size_t lead = s.size();
  while (lead > 0 && (static_cast<unsigned char>(s[lead - 1]) & 0xC0) == 0x80) --lead;
  if (lead > 0) {
    const auto first = static_cast<unsigned char>(s[lead - 1]);
    const size_t need = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 1;
    if (s.size() - (lead - 1) < need) s.resize(lead - 1);
  }
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
  return s + "\xE2\x80\xA6";
}
}  // namespace

std::string fragment(const std::string& html, const std::string& anchor) {
  bool cut;
  return noteHtml(html, anchor, cut);
}

std::string text(const std::string& html, const std::string& anchor, const size_t maxChars) {
  bool cutHtml;
  const std::string frag = noteHtml(html, anchor, cutHtml);
  if (frag.empty()) return std::string();
  // Source line breaks inside a paragraph are only wrapping: collapse every
  // run of whitespace, and let the block tags make the breaks.
  std::string flat;
  flat.reserve(frag.size());
  for (const char c : frag) {
    const bool space = std::isspace(static_cast<unsigned char>(c));
    if (space && !flat.empty() && flat.back() == ' ') continue;
    flat.push_back(space ? ' ' : c);
  }
  std::string plain = htmlToPlainText(flat, '\x01');
  plain.erase(std::remove(plain.begin(), plain.end(), '\x01'), plain.end());
  std::string out = trimLines(plain);
  if (out.size() > maxChars) {
    size_t cut = maxChars;
    while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;
    out.resize(cut);
    return withEllipsis(out);
  }
  return cutHtml && !out.empty() ? withEllipsis(out) : out;
}

Finder::Finder(std::string anchor) : anchor(std::move(anchor)) {}

void Finder::parse() {
  ++parseCount;
  sinceParse = 0;
  found = locate(buffer, anchor).start != std::string::npos;
  // A candidate whose tag has closed was not the note; one still open is
  // parsed again later.
  if (!found && buffer.find('>', lastCandidate) != std::string::npos) candidate = false;
}

bool Finder::feed(const char* data, const size_t size) {
  if (done || anchor.empty()) return false;
  buffer.append(data, size);
  scanned += size;
  sinceParse += size;
  if (!found) {
    // Only an element whose id or name is the anchor counts: the same text in
    // a class, a title or the prose is not the note. Each occurrence is looked
    // at once, when its end is in.
    size_t at = buffer.find(anchor, searchFrom);
    for (; at != std::string::npos && at + anchor.size() < buffer.size(); at = buffer.find(anchor, at + 1)) {
      if (idOrNameValueAt(buffer, at, anchor)) {
        candidate = true;
        lastCandidate = at;
      }
    }
    searchFrom = at != std::string::npos ? at : buffer.size() + 1 - std::min(buffer.size() + 1, anchor.size());
    if (candidate && (parseCount == 0 || sinceParse >= PARSE_EVERY) && std::memchr(data, '>', size) != nullptr) {
      parse();
    }
    if (!found) {
      // The window stays bounded until the element turns up.
      if (buffer.size() > WINDOW) {
        const size_t cut = buffer.size() - WINDOW;
        buffer.erase(0, cut);
        searchFrom = searchFrom > cut ? searchFrom - cut : 0;
        lastCandidate = lastCandidate > cut ? lastCandidate - cut : 0;
      }
      done = scanned >= MAX_SCAN;
      return !done;
    }
  }
  if (std::memchr(data, '>', size) != nullptr) {
    const Span span = locate(buffer, anchor);
    if (span.complete || buffer.size() - span.start >= MAX_FRAGMENT) done = true;
  }
  if (buffer.size() >= WINDOW + MAX_FRAGMENT || scanned >= MAX_SCAN) done = true;
  return !done;
}

std::string Finder::text(const size_t maxChars) const {
  // A candidate still waiting for its parse gets one at the end.
  if (!found && !(candidate && locate(buffer, anchor).start != std::string::npos)) return std::string();
  return note_text::text(buffer, anchor, maxChars);
}

std::vector<FootnoteEntry> spreadNotes(const std::vector<FootnoteEntry>& a, const std::vector<FootnoteEntry>& b,
                                       const size_t max) {
  std::vector<FootnoteEntry> notes;
  for (const auto* list : {&a, &b}) {
    for (const auto& note : *list) {
      if (notes.size() >= max) return notes;
      const bool seen = std::any_of(notes.begin(), notes.end(),
                                    [&](const FootnoteEntry& n) { return strcmp(n.href, note.href) == 0; });
      if (!seen) notes.push_back(note);
    }
  }
  return notes;
}

}  // namespace note_text
