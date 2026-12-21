#include "VisibleTextScanner.h"

#include <Logging.h>
#include <Utf8.h>
#include <XmlParserUtils.h>
#include <strings.h>

#include <cstring>

#include "VisibleTextUtils.h"
#include "htmlEntities.h"

namespace {
// Elements whose edges separate words even with no whitespace in the source.
bool isBlockElement(const char* name) {
  static const char* const BLOCKS[] = {"p",  "div", "br", "li", "h1",    "h2",         "h3",        "h4",      "h5",
                                       "h6", "tr",  "td", "th", "dt",    "dd",         "section",   "article", "aside",
                                       "hr", "pre", "ul", "ol", "table", "blockquote", "figcaption"};
  for (const char* const block : BLOCKS) {
    if (strcasecmp(name, block) == 0) return true;
  }
  return false;
}
}  // namespace

VisibleTextScanner::VisibleTextScanner(VisibleTextSink& sink) : sink_(sink) {
  parser_ = XML_ParserCreate(nullptr);
  if (!parser_) {
    LOG_ERR("VTS", "Failed to create XML parser");
    return;
  }
  XML_SetUserData(parser_, this);
  XML_SetElementHandler(parser_, startElement, endElement);
  XML_SetCharacterDataHandler(parser_, characterData);
  // HTML entities outside the XML set (&nbsp;), as ChapterHtmlSlimParser expands them.
  XML_SetDefaultHandlerExpand(parser_, defaultHandlerExpand);
}

VisibleTextScanner::~VisibleTextScanner() { destroyXmlParser(parser_); }

size_t VisibleTextScanner::write(const uint8_t* buffer, const size_t size) {
  // A short write tells the stream's source to stop reading.
  if (!parser_ || !parseOk_ || stopped_) return 0;
  if (XML_Parse(parser_, reinterpret_cast<const char*>(buffer), static_cast<int>(size), XML_FALSE) != XML_STATUS_OK) {
    // The layout parser ignores what follows </html>; so does this.
    if (!htmlEnded_ && XML_GetErrorCode(parser_) != XML_ERROR_ABORTED) {
      LOG_ERR("VTS", "XML parse error: %s", XML_ErrorString(XML_GetErrorCode(parser_)));
      parseOk_ = false;
    }
    stopped_ = true;
    return 0;
  }
  if (sink_.wantsStop()) {
    XML_StopParser(parser_, XML_FALSE);
    stopped_ = true;
    return 0;
  }
  return size;
}

bool VisibleTextScanner::finish() {
  if (!parser_ || !parseOk_ || stopped_) return ok();
  if (XML_Parse(parser_, "", 0, XML_TRUE) == XML_STATUS_ERROR && !htmlEnded_) {
    LOG_ERR("VTS", "Final XML parse error: %s", XML_ErrorString(XML_GetErrorCode(parser_)));
    parseOk_ = false;
  }
  return ok();
}

void XMLCALL VisibleTextScanner::startElement(void* userData, const XML_Char* name, const XML_Char**) {
  auto* self = static_cast<VisibleTextScanner*>(userData);
  if (strcasecmp(name, "body") == 0) self->insideBody_ = true;
  if (self->insideBody_ && (self->nonVisibleDepth_ > 0 || VisibleTextUtils::isNonVisibleElement(name))) {
    self->nonVisibleDepth_++;
  }
  if (self->insideBody_ && isBlockElement(name)) self->sink_.onBlockBreak();
}

void XMLCALL VisibleTextScanner::endElement(void* userData, const XML_Char* name) {
  auto* self = static_cast<VisibleTextScanner*>(userData);
  if (self->nonVisibleDepth_ > 0) self->nonVisibleDepth_--;
  if (self->insideBody_ && isBlockElement(name)) self->sink_.onBlockBreak();
  if (strcmp(name, "body") == 0) self->insideBody_ = false;
  if (strcmp(name, "html") == 0) self->htmlEnded_ = true;
}

void XMLCALL VisibleTextScanner::characterData(void* userData, const XML_Char* s, const int len) {
  auto* self = static_cast<VisibleTextScanner*>(userData);
  if (!self->insideBody_ || self->nonVisibleDepth_ > 0 || len <= 0) return;
  self->sink_.onVisibleText(s, static_cast<size_t>(len), self->offset_);
  const auto* ptr = reinterpret_cast<const unsigned char*>(s);
  const unsigned char* const end = ptr + len;
  while (ptr < end) {
    utf8NextCodepoint(&ptr);
    self->offset_++;
  }
}

void XMLCALL VisibleTextScanner::defaultHandlerExpand(void* userData, const XML_Char* s, const int len) {
  if (len < 3 || s[0] != '&' || s[len - 1] != ';') return;
  const char* const utf8Value = lookupHtmlEntity(s, static_cast<size_t>(len));
  if (utf8Value != nullptr) {
    characterData(userData, utf8Value, static_cast<int>(strlen(utf8Value)));
  } else {
    characterData(userData, s, len);  // unknown: kept as written, and counted so
  }
}
