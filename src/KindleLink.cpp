// Kindle, bare system: the reader's one Wi-Fi link (see KindleLink.h).
//
// The machine runs from the main loop (poll from HalGPIO::update, requests
// from WiFi.h and the "Connecting to Wi-Fi" step, KindleWifiConnect.cpp);
// opsMutex keeps it to one caller at a time, and view() hands a copy to any
// thread (the render task) without waiting for a helper run.
//
// The patched ActivityManager (tools/build.py) reports each push and each
// screen that closes: the screen a "Connecting to Wi-Fi" step was pushed
// over owns the link, and the link goes down when that screen closes, even
// if the feature never disconnects.

#include "KindleLink.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>

#include "KindleMaint.h"
#include "KindleServe.h"
#include "KindleSystem.h"

namespace kindle_link {
namespace {

std::mutex opsMutex;   // the machine
std::mutex viewMutex;  // shown
View shown;
std::unique_ptr<Machine> machine;  // made on the first request (opsMutex)

const char* command() {
  const char* cmd = std::getenv("CPK_WIFI_CMD");
  return kindle_system::bare() && cmd && *cmd ? cmd : nullptr;
}

void logLine(const char* line) { std::fprintf(stderr, "%s\n", line); }

Machine* get() {
  if (!machine) {
    const char* cmd = command();
    if (!cmd) return nullptr;
    machine.reset(new Machine(cmd, kindle_maint::commandTrusted, logLine));
  }
  return machine.get();
}

void publish(const Machine& m) {
  std::lock_guard<std::mutex> lock(viewMutex);
  shown = m.view();
}

}  // namespace

bool managed() {
  static const bool on = [] {
    const char* cmd = command();
    const bool trusted = cmd && kindle_maint::commandTrusted(cmd);
    if (cmd && !trusted) std::fprintf(stderr, "[kindle] wifi link: helper not trusted\n");
    return trusted;
  }();
  return on;
}

void requestUp(const void* owner) {
  std::lock_guard<std::mutex> lock(opsMutex);
  Machine* m = get();
  if (!m) return;
  m->requestUp(owner);
  publish(*m);
}

void release(const char* why) {
  std::lock_guard<std::mutex> lock(opsMutex);
  if (!machine) return;
  machine->release(why);
  publish(*machine);
}

void poll() {
  std::lock_guard<std::mutex> lock(opsMutex);
  if (!machine) return;
  const unsigned before = machine->view().generation;
  const long elapsed = machine->view().elapsedSec;
  machine->poll();
  if (machine->view().generation != before || machine->view().elapsedSec != elapsed) publish(*machine);
}

void downBeforeLeaving(const char* why) {
  std::lock_guard<std::mutex> lock(opsMutex);
  if (!machine) return;
  machine->downNow(why);
  publish(*machine);
}

void ownerGone(const void* activity) {
  std::lock_guard<std::mutex> lock(opsMutex);
  if (!machine) return;
  machine->ownerGone(activity);
  publish(*machine);
}

View view() {
  std::lock_guard<std::mutex> lock(viewMutex);
  return shown;
}

const void* owner() {
  std::lock_guard<std::mutex> lock(opsMutex);
  return machine ? machine->owner() : nullptr;
}

}  // namespace kindle_link

// --- hooks the patched ActivityManager calls (tools/build.py), main loop ------

namespace {
const void* lastPushedOver = nullptr;
}

// An activity was pushed over `parent` (the next onEnter is the new one's).
void kindleActivityPushedOver(const void* parent) { lastPushedOver = parent; }

// `activity` is about to close (onExit, then destroyed).
void kindleActivityExiting(const void* activity) {
  if (activity == lastPushedOver) lastPushedOver = nullptr;
  // File transfer or Calibre: the firewall closes and the servers stop
  // before the link goes (KindleServe.h).
  kindle_serve::ownerGone(activity);
  kindle_link::ownerGone(activity);
}

// The screen the current one was pushed over (the "Connecting to Wi-Fi"
// step's caller), or null.
const void* kindleActivityParent() { return lastPushedOver; }
