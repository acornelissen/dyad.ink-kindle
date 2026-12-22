// The power log's light and wifi fields (KindlePowerLog.h).
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#include "KindlePowerLog.h"

static int failed = 0;
static void check(const char* what, const std::string& got, const std::string& want) {
  if (got == want) {
    std::printf("ok   %s\n", what);
  } else {
    std::printf("FAIL %s: got '%s' want '%s'\n", what, got.c_str(), want.c_str());
    failed = 1;
  }
}

static void put(const std::string& root, const char* name, const char* text) {
  mkdir((root + name).c_str(), 0700);
  std::ofstream(root + name + "/brightness") << text;
}

int main() {
  using namespace kindle_power_log;
  char tmpl[] = "/tmp/kplXXXXXX";
  const std::string root = std::string(mkdtemp(tmpl)) + "/";
  check("no folder", lightText(root), "-1");
  put(root, "lm3697-bl0", "0\n");
  check("one folder: its level", lightText(root), "0");
  put(root, "lm3697-bl1", "1138\n");
  put(root, "max77796-bl", "78\n");
  check("Oasis 3: the lit folders by name", lightText(root), "lm3697-bl1 1138, max77796-bl 78");
  put(root, "lm3697-bl1", "0\n");
  put(root, "max77796-bl", "0\n");
  check("several, none lit", lightText(root), "0");
  put(root, "max77796-bl", "junk\n");
  put(root, "lm3697-bl1", "512\n");
  check("unreadable folder left out", lightText(root), "lm3697-bl1 512");

  check("bare, no wlan0", wifiText(true, true, false, false), "off");
  check("bare, wlan0 without address", wifiText(true, true, true, false), "on, no address");
  check("bare, joined", wifiText(true, true, true, true), "on");
  check("stock, radio off", wifiText(false, false, true, false), "off");
  check("stock, radio on", wifiText(false, true, true, true), "on");
  std::system(("rm -rf " + root).c_str());
  return failed;
}
