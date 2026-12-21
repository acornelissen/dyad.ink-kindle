#include "HalPowerManager.h"

#include <Arduino.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "HalGPIO.h"
#include "SimulatorLifecycle.h"

HalPowerManager powerManager;

void HalPowerManager::begin() {}
void HalPowerManager::startDeepSleep(HalGPIO &gpio,
                                     bool wakeOnHeldButton) const {
  if (wakeOnHeldButton)
    SimulatorLifecycle::rebootAsPowerWake();
  gpio.startDeepSleep();
}
#if FREEINK_DEVICE_PICCO
bool HalPowerManager::holdWhileUsbPowered(
    HalGPIO & /*gpio*/, void (* /*onStatus*/)(bool, uint16_t)) const {
  // No charger model: keep the existing host sleep/wake path available.
  return false;
}
#endif
void HalPowerManager::setPowerSaving(bool enable) {}
// Kindle: read the gas gauge from sysfs (cached for 30 s; the status bar asks
// every redraw). PW3 is a "wario" board; PW2/PW3 also expose their MAX77696
// PMIC as max77696-battery; the Scribe (MediaTek) uses bd71827_bat; the other
// paths cover other models. CPK_TEST_BATTERY_DIR (tests, absolute): its
// `capacity` is read first.
bool HalPowerManager::readBatteryPercentage(uint16_t &percent) const {
  if (const char *dir = std::getenv("CPK_TEST_BATTERY_DIR"); dir && dir[0] == '/') {
    const std::string path = std::string(dir) + "/capacity";
    if (FILE *f = std::fopen(path.c_str(), "r")) {
      int value = -1;
      const int n = std::fscanf(f, "%d", &value);
      std::fclose(f);
      if (n == 1 && value >= 0 && value <= 100) {
        percent = static_cast<uint16_t>(value);
        return true;
      }
    }
  }
  static const char *const kPaths[] = {
      "/sys/devices/system/wario_battery/wario_battery0/battery_capacity",
      "/sys/devices/system/yoshi_battery/yoshi_battery0/battery_capacity",
      "/sys/devices/system/luigi_battery/luigi_battery0/battery_capacity",
      "/sys/class/power_supply/bd7181x_bat/capacity",
      "/sys/class/power_supply/bd71827_bat/capacity",
      "/sys/class/power_supply/max77696-battery/capacity",  // PW2/PW3 PMIC
      "/sys/class/power_supply/max77796-battery/capacity",
  };
  for (const char *path : kPaths) {
    if (FILE *f = std::fopen(path, "r")) {
      int value = -1;
      // Some kernels print "85%", others "85".
      const int n = std::fscanf(f, "%d", &value);
      std::fclose(f);
      if (n == 1 && value >= 0 && value <= 100) {
        percent = static_cast<uint16_t>(value);
        return true;
      }
    }
  }
  return false;
}

uint16_t HalPowerManager::getBatteryPercentage() const {
  static uint16_t cached = 100;
  static unsigned long lastRead = 0;
  static bool haveRead = false;
  if (haveRead && millis() - lastRead < 30000)
    return cached;
  haveRead = true;
  lastRead = millis();
  uint16_t value = 0;
  if (readBatteryPercentage(value))
    cached = value;
  return cached;
}

HalPowerManager::Lock::Lock() {}
HalPowerManager::Lock::~Lock() {}
