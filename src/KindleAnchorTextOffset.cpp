// Adapted from dyad.ink 54f68caf (CrossPoint Reader #4887). Bound the
// second pass over untrusted chapter HTML while the renderer holds its lock.
#include "KindleAnchorTextOffset.h"

#include <HalStorage.h>
#include <Utf8.h>
#include <XmlParserUtils.h>
#include <expat.h>
#include <strings.h>

#include <algorithm>
#include <cstring>

#include "Epub/VisibleTextUtils.h"
#include "Epub/htmlEntities.h"

namespace {

constexpr int READ_SIZE = 1024;
constexpr int MAX_BYTES = 2 * 1024 * 1024;
constexpr int MAX_DEPTH = 256;

struct Finder {
  XML_Parser parser;
  const char* anchor;
  uint32_t offset = 0;
  int depth = 0;
  uint16_t nonVisibleDepth = 0;
  bool insideBody = false;
  bool anchorSeen = false;
  bool done = false;
};

void XMLCALL onStart(void* userData, const XML_Char* name, const XML_Char** atts) {
  auto& f = *static_cast<Finder*>(userData);
  if (++f.depth > MAX_DEPTH) {
    XML_StopParser(f.parser, XML_FALSE);
    return;
  }
  if (strcasecmp(name, "body") == 0) f.insideBody = true;
  if (!f.insideBody) return;
  if (f.nonVisibleDepth > 0 || VisibleTextUtils::isNonVisibleElement(name)) f.nonVisibleDepth++;
  for (int i = 0; !f.anchorSeen && atts[i]; i += 2) {
    f.anchorSeen = strcmp(atts[i], "id") == 0 && strcmp(atts[i + 1], f.anchor) == 0;
  }
}

void XMLCALL onEnd(void* userData, const XML_Char* name) {
  auto& f = *static_cast<Finder*>(userData);
  --f.depth;
  if (f.nonVisibleDepth > 0) f.nonVisibleDepth--;
  if (strcasecmp(name, "body") == 0) f.insideBody = false;
}

void XMLCALL onText(void* userData, const XML_Char* text, const int len) {
  auto& f = *static_cast<Finder*>(userData);
  if (!f.insideBody || f.nonVisibleDepth > 0 || f.done) return;
  const auto* ptr = reinterpret_cast<const unsigned char*>(text);
  const auto* const end = ptr + len;
  while (ptr < end) {
    // A page starts at its first drawn character, so skipped text would resolve to the page before.
    const uint32_t cp = utf8NextCodepoint(&ptr);
    const bool drawn = cp != ' ' && cp != '\t' && cp != '\r' && cp != '\n' && cp != 0xFEFF;
    if (f.anchorSeen && drawn) {
      f.done = true;
      XML_StopParser(f.parser, XML_FALSE);
      return;
    }
    f.offset++;
  }
}

void XMLCALL onDefault(void* userData, const XML_Char* text, const int len) {
  if (len < 3 || text[0] != '&' || text[len - 1] != ';') return;
  const char* value = lookupHtmlEntity(text, static_cast<size_t>(len));
  onText(userData, value ? value : text, value ? static_cast<int>(strlen(value)) : len);
}

}  // namespace

std::optional<uint32_t> findAnchorTextOffset(const std::string& htmlPath, const std::string& anchor) {
  if (anchor.empty() || anchor.find('\0') != std::string::npos) return std::nullopt;
  HalFile file;
  if (!Storage.openFileForRead("ATO", htmlPath, file)) return std::nullopt;

  XML_Parser parser = XML_ParserCreate(nullptr);
  if (!parser) return std::nullopt;
  Finder finder{parser, anchor.c_str()};
  XML_SetUserData(parser, &finder);
  XML_SetElementHandler(parser, onStart, onEnd);
  XML_SetCharacterDataHandler(parser, onText);
  XML_SetDefaultHandlerExpand(parser, onDefault);

  int remaining = MAX_BYTES;
  while (!finder.done && remaining > 0 && file.available() > 0) {
    const int size = std::min(remaining, READ_SIZE);
    void* const buffer = XML_GetBuffer(parser, size);
    const int len = buffer ? file.read(buffer, size) : 0;
    if (len <= 0 || XML_ParseBuffer(parser, len, file.available() == 0) != XML_STATUS_OK) break;
    remaining -= len;
  }
  destroyXmlParser(parser);
  return finder.done ? std::optional<uint32_t>(finder.offset) : std::nullopt;
}
