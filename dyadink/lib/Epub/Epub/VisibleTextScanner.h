#pragma once

#include <Print.h>
#include <expat.h>

#include <cstddef>
#include <cstdint>

// Receives a chapter's visible text from VisibleTextScanner.
class VisibleTextSink {
 public:
  virtual ~VisibleTextSink() = default;
  // A run of visible text, UTF-8, not NUL-terminated. `firstOffset` is the
  // visible-text offset of its first codepoint; the rest follow one by one.
  virtual void onVisibleText(const char* utf8, size_t len, uint32_t firstOffset) = 0;
  // A block boundary (a paragraph, a line break, a table cell): the text on
  // either side is not one word, though no whitespace may separate it.
  virtual void onBlockBreak() {}
  // Checked after each chunk; true stops the scan early: write() then returns
  // 0, which a source that allows an early stop takes as the end.
  virtual bool wantsStop() const { return false; }
};

// Streams a chapter's XHTML (Epub::readItemContentsToStream) and reports its
// visible text with the offsets ChapterHtmlSlimParser records for pages, so a
// position found here resolves through Section::getPageForVisibleTextOffset.
// The counting rules must stay the same as that parser's characterData():
// every codepoint inside <body> outside head/style/script/title/rp, with HTML
// entities expanded. A change to either needs the same change to the other.
class VisibleTextScanner final : public Print {
 public:
  explicit VisibleTextScanner(VisibleTextSink& sink);
  ~VisibleTextScanner() override;
  VisibleTextScanner(const VisibleTextScanner&) = delete;
  VisibleTextScanner& operator=(const VisibleTextScanner&) = delete;

  // False when the parser could not be created or the XHTML did not parse.
  bool ok() const { return parser_ != nullptr && parseOk_; }
  // After the last chunk. Returns ok().
  bool finish();
  // Visible codepoints counted so far.
  uint32_t visibleTextOffset() const { return offset_; }

  // Both return 0 once the scan has stopped (the sink's wish, or bad markup).
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* buffer, size_t size) override;

 private:
  static void XMLCALL startElement(void* userData, const XML_Char* name, const XML_Char** atts);
  static void XMLCALL endElement(void* userData, const XML_Char* name);
  static void XMLCALL characterData(void* userData, const XML_Char* s, int len);
  static void XMLCALL defaultHandlerExpand(void* userData, const XML_Char* s, int len);

  VisibleTextSink& sink_;
  XML_Parser parser_ = nullptr;
  bool parseOk_ = true;
  bool stopped_ = false;
  bool insideBody_ = false;
  bool htmlEnded_ = false;
  int nonVisibleDepth_ = 0;
  uint32_t offset_ = 0;
};
