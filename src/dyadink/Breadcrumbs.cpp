#include "Breadcrumbs.h"

#include <I18n.h>

#include <vector>

namespace breadcrumbs {

namespace {
std::vector<std::string> parents;
std::string own;
std::string overlayParent;
bool overlay = false;
const std::string NONE;
}  // namespace

void push() {
  parents.push_back(own);
  own.clear();
}

void pop() {
  if (parents.empty()) {
    own.clear();
    return;
  }
  own = parents.back();
  parents.pop_back();
}

void reset(const bool home) {
  parents.clear();
  own.clear();
  if (!home) parents.emplace_back(tr(STR_HOME_SHORTCUT));
}

void noteTitle(const char* title) {
  if (!overlay) own = title ? title : "";
}

const std::string& parent() {
  if (overlay) return overlayParent;
  return parents.empty() ? NONE : parents.back();
}

const std::string& current() { return own; }

void beginOverlay() {
  overlayParent = own;
  overlay = true;
}

void endOverlay() { overlay = false; }

}  // namespace breadcrumbs
