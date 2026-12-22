// Host test for Home's rows and the Get books hub (KindleGetBooks.h).
//   g++ -std=c++17 -Isrc tests/kindle_get_books_test.cpp -o /tmp/kgb && /tmp/kgb
#include "KindleGetBooks.h"

#include <cstdio>
#include <initializer_list>

static int failures = 0;
static void expect(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

using kindle_get_books::Device;
using kindle_get_books::Row;

static bool same(const Device& d, std::initializer_list<Row> want) {
  Row got[kindle_get_books::kMaxRows];
  const int n = kindle_get_books::rows(d, got);
  if (n != static_cast<int>(want.size())) return false;
  int i = 0;
  for (const Row r : want) {
    if (got[i++] != r) return false;
  }
  return true;
}

int main() {
  {
    using namespace kindle_home;
    using H = kindle_home::Row;
    expect(kCount == 5, "Home has five rows");
    expect(rowAt(0) == H::Library && rowAt(1) == H::BrowseFiles && rowAt(2) == H::GetBooks &&
               rowAt(3) == H::Settings && rowAt(4) == H::Power,
           "order: Library, Browse files, Get books, Settings, Power");
    expect(indexOf(H::Power) == kCount - 1, "Power is last");
    expect(rowAt(-1) == H::Library && rowAt(5) == H::Library, "out of range: Library");
  }

  Device framework;
  framework.network = framework.servers = true;
  expect(same(framework, {Row::Catalogues, Row::WifiTransfer, Row::Calibre}),
         "framework with network: Catalogues, Wi-Fi transfer, Calibre");

  Device frameworkPlugins = framework;
  frameworkPlugins.plugins = true;
  expect(same(frameworkPlugins, {Row::Catalogues, Row::Plugins, Row::WifiTransfer, Row::Calibre}),
         "plugins on: Plugins after Catalogues");

  Device bareHelper;
  bareHelper.network = bareHelper.servers = true;
  bareHelper.usbTransfer = true;
  expect(same(bareHelper, {Row::Catalogues, Row::WifiTransfer, Row::Calibre, Row::UsbTransfer}),
         "bare with a Wi-Fi helper and USB: USB transfer last");

  Device bareNetOnly;
  bareNetOnly.network = true;  // CPK_NETWORK=1 without a helper: no servers
  expect(same(bareNetOnly, {Row::Catalogues}), "network without servers: Catalogues only");

  Device bareUsb;
  bareUsb.usbTransfer = true;
  expect(same(bareUsb, {Row::UsbTransfer}), "bare offline with USB: USB transfer only");

  Device bareOffline;
  expect(same(bareOffline, {Row::Empty}), "bare offline, no USB: the empty state");

  Device offlinePlugins;
  offlinePlugins.plugins = true;
  expect(same(offlinePlugins, {Row::Plugins}), "offline with plugins: Plugins only, no empty state");

  Device all;
  all.network = all.servers = all.plugins = all.usbTransfer = true;
  Row out[kindle_get_books::kMaxRows];
  expect(kindle_get_books::rows(all, out) == kindle_get_books::kMaxRows, "every row fits kMaxRows");

  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  return failures ? 1 : 0;
}
