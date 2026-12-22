// libFuzzer harness: the port's body parsers (src/WebServer.cpp) on their
// own, faster than a whole request: parseMultipart (the first input line is
// the Content-Type, the rest the body), parseArgs on the body as a query or
// urlencoded form, and urlDecodeStd.
//
// Properties (abort = finding): every part lies inside the body; a decoded
// string is never longer than its input.
#include "fuzz_common.h"

#include "WebServer.cpp"  // its parsers live in an anonymous namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size > (1u << 20)) return 0;
  const std::string input(reinterpret_cast<const char*>(data), size);
  const size_t newline = input.find('\n');
  const std::string contentType = newline == std::string::npos ? input : input.substr(0, newline);
  const std::string body = newline == std::string::npos ? std::string() : input.substr(newline + 1);

  for (const MultipartPart& part : parseMultipart(contentType, body)) {
    if (part.offset > body.size() || part.length > body.size() - part.offset)
      fuzz::fail("multipart part outside the body",
                 std::to_string(part.offset) + "+" + std::to_string(part.length) + " of " + std::to_string(body.size()));
    // What handleClient does with a text field and an upload's chunks.
    volatile size_t sum = String(body.substr(part.offset, part.length)).s.size();
    for (size_t offset = 0; offset < part.length; offset += UPLOAD_CHUNK_SIZE) {
      const size_t n = std::min(UPLOAD_CHUNK_SIZE, part.length - offset);
      sum += static_cast<uint8_t>(body.data()[part.offset + offset + n - 1]);
    }
    (void)sum;
  }

  std::vector<std::pair<String, String>> args;
  parseArgs(body, args);
  for (const auto& kv : args) {
    if (kv.first.s.size() + kv.second.s.size() > body.size()) fuzz::fail("arguments longer than the body", "");
  }
  if (urlDecodeStd(input).size() > input.size()) fuzz::fail("decoded string longer than its input", "");
  return 0;
}
