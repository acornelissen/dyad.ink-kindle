// Kindle: the device facts behind kindle_rows::shown() (see the header).

#include "KindleSettingsRows.h"

#include "KindleMaintAccess.h"
#include "KindleInput.h"
#include "KindleNet.h"
#include "KindleSystem.h"
#include "KindleWifi.h"

bool kindlePowerdOwnsSleep();  // Kindle HAL (HalGPIO.cpp)

namespace kindle_rows {

Device current() {
  Device d;
  d.bare = kindle_system::bare();
  d.network = kindle_net::networkAllowed();
  d.wifiHelper = d.bare && kindle_wifi::available();
  d.maintHelper = d.bare && kindle_maint::available();
  d.powerdSleep = kindlePowerdOwnsSleep();
  d.pageKeys = kindle_input::hasPageKeys();
  return d;
}

}  // namespace kindle_rows

// Patched isHiddenOnDevice() (SettingsList.h, tools/build.py).
bool kindleHidesSetting(const char* key) {
  const kindle_rows::Row row = kindle_rows::rowForKey(key);
  return row != kindle_rows::Row::Other && !kindle_rows::shown(row, kindle_rows::current());
}
