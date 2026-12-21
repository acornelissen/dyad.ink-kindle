// Kindle, bare system: KOReader sync glue (see KindleKosync.h).
//
// KOReaderCredentialStore's loadFromFile/saveToFile are declared again by a
// tools/build.py patch, so every caller (KOREADER_STORE.saveToFile() in the
// settings screens) lands here: framework = the firmware's file as before,
// bare = the private file. The patched getBaseUrl(), SyncRequest::account(),
// sync and sign-in screens and Sync on sleep call the functions below.
// Log lines never carry the user name, password, headers or server.

#include "KindleKosync.h"

#include <ArduinoJson.h>
#include <KOReaderCredentialStore.h>
#include <MD5Builder.h>

#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "KindleLink.h"
#include "KindleNet.h"
#include "SimHttpFetch.h"
#include "SimulatorStorageRoot.h"

bool kindleBare();  // Kindle HAL: no Amazon framework

namespace {

void wipe(std::string& s) {
  std::fill(s.begin(), s.end(), '\0');
  s.clear();
}

std::string sharedPath() {
  std::string root = crosspoint_simulator::storageRoot();
  while (root.size() > 1 && root.back() == '/') root.pop_back();
  return root + kindle_kosync::kSharedFile;
}

}  // namespace

bool KOReaderCredentialStore::loadFromFile() {
  if (!kindleBare()) return PersistableStore<KOReaderCredentialStore>::loadFromFile();
  std::string json;
  bool wiped = false;
  const kindle_kosync::Read r = kindle_kosync::loadBare(sharedPath(), kindle_kosync::credDir(), json, wiped);
  if (wiped) std::fprintf(stderr, "[kindle] kosync: removed koreader.json from the storage (bare: not used)\n");
  if (r == kindle_kosync::Read::Refused)
    std::fprintf(stderr, "[kindle] kosync: credential file refused (not a private regular file, or too large)\n");
  if (r != kindle_kosync::Read::Ok) return false;
  bool ok = false;
  bool doResave = false;
  {
    std::lock_guard<std::mutex> lock(storeMutex);
    resaveRequested = false;
    JsonDocument doc;
    const DeserializationError error = deserializeJson(doc, json);
    wipe(json);
    if (error) {
      std::fprintf(stderr, "[kindle] kosync: credential file unreadable\n");
      return false;
    }
    ok = fromJson(doc.as<JsonVariantConst>());
    doResave = resaveRequested;
    resaveRequested = false;
  }
  if (ok && doResave) saveToFile();
  return ok;
}

bool KOReaderCredentialStore::saveToFile() const {
  if (!kindleBare()) return PersistableStore<KOReaderCredentialStore>::saveToFile();
  std::lock_guard<std::mutex> lock(storeMutex);
  JsonDocument doc;
  toJson(doc);
  std::string json;
  serializeJson(doc, json);
  const bool ok = kindle_kosync::writeFile(kindle_kosync::credDir(), kindle_kosync::kCredFile, json);
  wipe(json);
  if (!ok) std::fprintf(stderr, "[kindle] kosync: could not save the sync settings\n");
  return ok;
}

// The firmware's base URL through the rule (patched getBaseUrl()).
std::string kindleKosyncBaseUrl(const std::string& setting, const std::string& upstream) {
  return kindle_kosync::baseUrl(kindleBare(), setting, upstream);
}

// The sync and sign-in screens: the words to show when the server is
// refused (bare, not https), else nullptr.
const char* kindleKosyncRefused() {
  if (!kindleBare() || !KOREADER_STORE.getBaseUrl().empty()) return nullptr;
  std::fprintf(stderr, "[kindle] kosync: server refused (https only)\n");
  return kindle_kosync::kHttpRefusedText;
}

// SyncRequest::account() on a bare system: the bookmark and reading-session
// files on the storage keep this to notice an account change; a digest, so
// they carry neither the user name nor the server.
std::string kindleSyncAccount() {
  MD5Builder md5;
  md5.begin();
  md5.add(KOREADER_STORE.getUsername().c_str());
  md5.add("\n");
  md5.add(KOREADER_STORE.getBaseUrl().c_str());
  md5.calculate();
  return std::string("kindle:") + md5.toString().c_str();
}

// Sync on sleep, bare (patched main.cpp syncBookOnSleep): brings the link
// up and starts the time cap for joining and every request. False = skip.
bool kindleSleepSyncBegin() {
  if (kindleKosyncRefused()) {
    std::fprintf(stderr, "[kindle] sync on sleep: skipped (server refused)\n");
    return false;
  }
  if (!kindle_net::networkAllowed() || !kindle_link::managed()) {
    std::fprintf(stderr, "[kindle] sync on sleep: skipped (network features off)\n");
    return false;
  }
  const long long start = kindle_net::nowMs();
  sim_http_fetch::deadlineMs().store(start + kindle_kosync::kSleepSyncCapMs);
  kindle_link::requestUp(nullptr);
  while (true) {
    kindle_link::poll();
    const kindle_link::State state = kindle_link::view().state;
    if (state == kindle_link::State::Up) {
      std::fprintf(stderr, "[kindle] sync on sleep: link up after %lld ms\n", kindle_net::nowMs() - start);
      return true;
    }
    if (state == kindle_link::State::Failed || state == kindle_link::State::Down) {
      std::fprintf(stderr, "[kindle] sync on sleep: skipped (no link)\n");
      return false;
    }
    if (kindle_net::nowMs() - start >= kindle_kosync::kSleepSyncCapMs) {
      std::fprintf(stderr, "[kindle] sync on sleep: skipped (link not up within the time cap)\n");
      return false;
    }
    usleep(100 * 1000);
  }
}

// After the sleep sync (any way out of it): no more requests, link down now.
void kindleSleepSyncEnd() {
  sim_http_fetch::deadlineMs().store(0);
  kindle_link::downBeforeLeaving("sleep sync");
}
