#pragma once
// Kindle: Home's five fixed rows and the "Get books" hub (plan step 5,
// docs/navigation-plan.md). Rules only, so tests/kindle_get_books_test.cpp
// covers them; the screen is KindleGetBooksActivity.cpp and tools/build.py
// patches HomeActivity.h/.cpp to use the table.

namespace kindle_home {

// Below the recent-book tile(s), in this order, in every theme and mode.
enum class Row { Library, BrowseFiles, GetBooks, Settings, Power };
constexpr Row kRows[] = {Row::Library, Row::BrowseFiles, Row::GetBooks, Row::Settings, Row::Power};
constexpr int kCount = static_cast<int>(sizeof(kRows) / sizeof(kRows[0]));

// The row at menu index `i` (after the recent books); Library if out of range.
inline Row rowAt(const int i) { return i >= 0 && i < kCount ? kRows[i] : Row::Library; }

inline int indexOf(const Row row) {
  for (int i = 0; i < kCount; ++i) {
    if (kRows[i] == row) return i;
  }
  return 0;
}

}  // namespace kindle_home

namespace kindle_get_books {

struct Device {
  bool network = false;      // outgoing network allowed (kindle_net::networkAllowed)
  bool servers = false;      // servers allowed (kindle_net::serversAllowed)
  bool plugins = false;      // the firmware's plugin system is on
  bool usbTransfer = false;  // bare and CPK_USB_TRANSFER=1 (kindleUsbTransfer)
};

enum class Row {
  Catalogues,    // OPDS: the server list, or straight into the only server
  Plugins,       // the plugin catalogue
  WifiTransfer,  // the web server, joining Wi-Fi first (no mode picker)
  Calibre,       // Calibre wireless
  UsbTransfer,   // bare: confirms, then exit status 12
  Empty,         // nothing here can bring books in: says how instead
};
constexpr int kMaxRows = 5;

// The rows for this device, in order; returns how many (at least 1: Empty
// when no other row shows). Hotspot is never offered.
inline int rows(const Device& d, Row out[kMaxRows]) {
  int n = 0;
  if (d.network) out[n++] = Row::Catalogues;
  if (d.plugins) out[n++] = Row::Plugins;
  if (d.servers) out[n++] = Row::WifiTransfer;
  if (d.servers) out[n++] = Row::Calibre;
  if (d.usbTransfer) out[n++] = Row::UsbTransfer;
  if (n == 0) out[n++] = Row::Empty;
  return n;
}

}  // namespace kindle_get_books
