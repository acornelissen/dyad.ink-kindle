// Inline IDs are omitted from Section's anchor map. The fallback must count
// visible codepoints the same way as the page layout, including whitespace.
#include <unistd.h>
#include "test_dir.h"
#include "KindleAnchorTextOffset.h"

#include <cassert>
#include <fstream>

int main() {
  TestDir dir("kindle-anchor", "CPK_ANCHOR_TEST_DIR");
  assert(!dir.path.empty());
  setenv("CROSSPOINT_SIM_SD", dir.path.c_str(), 1);
  const char* path = "/chapter.html";
  auto write = [&](const std::string& html) {
    std::ofstream file(dir.path + path, std::ios::binary);
    file << html;
    assert(file.good());
  };
  assert(!findAnchorTextOffset(path, "missing"));
  write("<html><head><title>Skip</title></head><body>é&amp;&#233;<script>skip</script>"
        "<span id='note'>\n  &#xfeff;Note</span><span id='end'/></body></html>");
  assert(findAnchorTextOffset(path, "note") == 7u);
  assert(!findAnchorTextOffset(path, "end"));
  assert(!findAnchorTextOffset(path, "missing"));
  write("<body>" + std::string(1014, 'a') + "<span id='split'/> Note</body>");
  assert(findAnchorTextOffset(path, "split") == 1015u);
  write("<body><span id='note'> <bad></span>Note");
  assert(!findAnchorTextOffset(path, "note"));
  write("<body>" + std::string(2 * 1024 * 1024, 'x') + "<span id='late'>Note</span></body>");
  assert(!findAnchorTextOffset(path, "late"));
  std::string nested = "<body>";
  for (int i = 0; i < 1024; ++i) nested += "<p>";
  write(nested + "<span id='deep'>Note</span>");
  assert(!findAnchorTextOffset(path, "deep"));
  puts("Kindle inline anchor tests passed");
}
