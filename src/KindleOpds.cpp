// Kindle, bare system: OPDS catalogue list and OAuth tokens in the
// credential folder (see KindleOpds.h).
//
// OpdsServerStore's and OpdsTokenStore's loadFromFile/saveToFile are
// declared again by tools/build.py patches, so every caller (start-up, the
// catalogue settings screens, the token refresh in the browser) lands here:
// framework = the firmware's files as before, bare = the private files.
// Log lines never carry names, URLs, logins or tokens.

#include "KindleOpds.h"

#include <OpdsServerStore.h>
#include <OpdsTokenStore.h>

#include "KindlePrivateStore.h"

bool kindleBare();  // Kindle HAL: no Amazon framework

bool OpdsServerStore::loadFromFile() {
  if (!kindleBare()) return PersistableStore<OpdsServerStore>::loadFromFile();
  return kindle_private_store::load(kindle_opds::kServers, "opds", *this, storeMutex, resaveRequested);
}

bool OpdsServerStore::saveToFile() const {
  if (!kindleBare()) return PersistableStore<OpdsServerStore>::saveToFile();
  return kindle_private_store::save(kindle_opds::kServers, "opds", "the catalogue list", *this, storeMutex);
}

bool OpdsTokenStore::loadFromFile() {
  if (!kindleBare()) return PersistableStore<OpdsTokenStore>::loadFromFile();
  return kindle_private_store::load(kindle_opds::kTokens, "opds", *this, storeMutex, resaveRequested);
}

bool OpdsTokenStore::saveToFile() const {
  if (!kindleBare()) return PersistableStore<OpdsTokenStore>::saveToFile();
  return kindle_private_store::save(kindle_opds::kTokens, "opds", "the catalogue sign-in tokens", *this, storeMutex);
}
