#pragma once
// Kindle, bare system: a firmware PersistableStore loaded from and saved to
// its private file (KindlePrivateFile.h) instead of /.crosspoint/ on the
// storage. The stores' loadFromFile/saveToFile are declared again by
// tools/build.py patches; their bare branch calls load()/save() below with
// the store's own mutex and resave flag (same locking as PersistableStore).
// Log lines name the store and the file, never its contents.

#include <ArduinoJson.h>

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <string>

#include "KindlePrivateFile.h"
#include "SimulatorStorageRoot.h"

namespace kindle_private_store {

inline void wipe(std::string& s) {
  std::fill(s.begin(), s.end(), '\0');
  s.clear();
}

// Wipes the storage copy, reads the private file and hands it to
// store.fromJson() under `mutex`; saves again if fromJson asked for it.
// `tag` names the store in log lines ("kosync", "opds").
template <typename T>
bool load(const kindle_private_file::Store& spec, const char* tag, T& store, std::mutex& mutex, bool& resaveFlag) {
  std::string json;
  bool wiped = false;
  const kindle_private_file::Read r =
      kindle_private_file::loadBare(spec, kindle_private_file::sharedPath(crosspoint_simulator::storageRoot(), spec),
                                    kindle_private_file::credDir(), json, wiped);
  if (wiped) std::fprintf(stderr, "[kindle] %s: removed %s from the storage (bare: not used)\n", tag, spec.file);
  if (r == kindle_private_file::Read::Refused)
    std::fprintf(stderr, "[kindle] %s: credential file refused (not a private regular file, or too large)\n", tag);
  if (r != kindle_private_file::Read::Ok) return false;
  bool ok = false;
  bool doResave = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    resaveFlag = false;
    JsonDocument doc;
    const DeserializationError error = deserializeJson(doc, json);
    wipe(json);
    if (error) {
      std::fprintf(stderr, "[kindle] %s: credential file unreadable\n", tag);
      return false;
    }
    ok = store.fromJson(doc.as<JsonVariantConst>());
    doResave = resaveFlag;
    resaveFlag = false;
  }
  if (ok && doResave) store.saveToFile();
  return ok;
}

// Writes store.toJson() to the private file under `mutex`. `what` names
// the data in the failure line ("the sync settings").
template <typename T>
bool save(const kindle_private_file::Store& spec, const char* tag, const char* what, const T& store,
          std::mutex& mutex) {
  std::lock_guard<std::mutex> lock(mutex);
  JsonDocument doc;
  store.toJson(doc);
  std::string json;
  serializeJson(doc, json);
  const bool ok = kindle_private_file::writeFile(kindle_private_file::credDir(), spec.file, json, spec.maxBytes);
  wipe(json);
  if (!ok) std::fprintf(stderr, "[kindle] %s: could not save %s\n", tag, what);
  return ok;
}

}  // namespace kindle_private_store
