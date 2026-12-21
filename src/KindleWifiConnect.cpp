// Kindle, bare system: the "Connecting to Wi-Fi…" step (see the header).
//
// Shows no network name and no address (the helper picks the network; the
// reader never knows which). Log lines carry the outcome only.

#include "KindleWifiConnect.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>

#include "KindleLink.h"
#include "KindleNet.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"

const void* kindleActivityParent();  // KindleLink.cpp

namespace kindle_connect {
namespace {

// As the Maintenance screen: the elapsed time moves on every 5 seconds.
constexpr long kTickSec = 5;

enum class Phase { Connecting, Failed };

// Main loop only.
const void* owner = nullptr;
bool done = false;  // Connected or Cancelled was returned

// Written by the main loop, read by the render task.
std::atomic<Phase> phase{Phase::Connecting};
std::mutex failureMutex;
std::string failure;  // guarded by failureMutex
std::atomic<long> elapsedSec{0};

// What the screen last showed (render task), so loop() redraws on a change.
std::atomic<unsigned> shownGeneration{0};
std::atomic<long> shownTick{-1};

void fail(const std::string& text) {
  {
    std::lock_guard<std::mutex> lock(failureMutex);
    failure = text;
  }
  phase = Phase::Failed;
}

std::string failureText(const std::string& reason) {
  if (reason == kindle_link::kNoSavedNetwork) return "No saved Wi-Fi network. Add one in Settings > Connectivity > Wi-Fi.";
  return "Failed: " + reason;
}

void start() {
  done = false;
  elapsedSec = 0;
  shownTick = -1;
  phase = Phase::Connecting;
  if (!kindle_net::networkAllowed()) {
    std::fprintf(stderr, "[kindle] wifi connect: network features off\n");
    fail("Network features are off.");
    return;
  }
  if (!kindle_link::managed()) {
    // CPK_NETWORK=1 without a helper: Wi-Fi is managed outside CrossPoint.
    if (!kindle_net::ipv4()) fail("Failed: no Wi-Fi connection");
    return;
  }
  kindle_link::requestUp(owner);
}

}  // namespace

void enter() {
  owner = kindleActivityParent();
  std::fprintf(stderr, "[kindle] wifi connect: started\n");
  start();
}

Step loop(MappedInputManager& input) {
  if (done) return Step::Waiting;
  if (input.wasReleased(MappedInputManager::Button::Back)) {
    std::fprintf(stderr, "[kindle] wifi connect: cancelled\n");
    if (kindle_link::managed()) kindle_link::release("cancelled");
    done = true;
    return Step::Cancelled;
  }
  if (phase == Phase::Failed) {
    int x = 0, y = 0;
    if (input.wasReleased(MappedInputManager::Button::Confirm) || input.wasScreenTapped(x, y)) {
      std::fprintf(stderr, "[kindle] wifi connect: trying again\n");
      start();
      return Step::Redraw;
    }
    return Step::Waiting;
  }
  if (!kindle_link::managed()) {
    // Phase Connecting without a helper means an address was there.
    done = true;
    std::fprintf(stderr, "[kindle] wifi connect: connected\n");
    return Step::Connected;
  }
  const kindle_link::View v = kindle_link::view();
  switch (v.state) {
    case kindle_link::State::Up:
      done = true;
      std::fprintf(stderr, "[kindle] wifi connect: connected\n");
      return Step::Connected;
    case kindle_link::State::Failed:
      // The reason is shown, never logged (it may name a network).
      std::fprintf(stderr, "[kindle] wifi connect: failed\n");
      fail(failureText(v.reason));
      return Step::Redraw;
    case kindle_link::State::Down:
      // Released elsewhere while waiting (never asked again from here, so
      // nothing can loop): shown as a failure, a tap tries again.
      std::fprintf(stderr, "[kindle] wifi connect: interrupted\n");
      fail("Failed: interrupted");
      return Step::Redraw;
    case kindle_link::State::ComingUp:
      break;
  }
  elapsedSec = v.elapsedSec;
  if (v.elapsedSec / kTickSec != shownTick) return Step::Redraw;
  return Step::Waiting;
}

void exit() {
  // Left without a result (Home, sleep): the request is not left pending.
  if (!done && kindle_link::managed()) kindle_link::release("left the step");
  done = true;
  owner = nullptr;
}

void render(GfxRenderer& renderer, MappedInputManager& input) {
  renderer.clearScreen();
  auto& theme = UITheme::getInstance();
  const auto metrics = theme.getMetrics();
  const Rect screen = theme.getScreenSafeArea(renderer, true, false);
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, "Wi-Fi");

  const int x = screen.x + metrics.contentSidePadding;
  const int width = screen.width - metrics.contentSidePadding * 2;
  const Rect body{x, screen.y, width, screen.height};
  const bool failed = phase == Phase::Failed;
  if (failed) {
    std::string text;
    {
      std::lock_guard<std::mutex> lock(failureMutex);
      text = failure;
    }
    const int line = renderer.getLineHeight(UI_12_FONT_ID);
    const Rect top{x, screen.y, width, screen.height / 2 - line / 2};
    UITheme::drawCenteredWrappedText(renderer, top, UI_12_FONT_ID, text.c_str(), 3, true, EpdFontFamily::BOLD,
                                     UITheme::TextVerticalAlignment::BOTTOM);
    if (input.hasTouch()) {
      const Rect below{x, screen.y + screen.height / 2 + line / 2, width, screen.height / 4};
      UITheme::drawCenteredWrappedText(renderer, below, UI_10_FONT_ID, tr(STR_TAP_TO_RETRY), 2, true,
                                       EpdFontFamily::REGULAR, UITheme::TextVerticalAlignment::TOP);
    }
  } else {
    const long sec = elapsedSec;
    shownTick = sec / kTickSec;
    char text[64];
    if (sec >= kTickSec)
      std::snprintf(text, sizeof(text), "Connecting to Wi-Fi… %ld s", sec);
    else
      std::snprintf(text, sizeof(text), "Connecting to Wi-Fi…");
    UITheme::drawCenteredWrappedText(renderer, body, UI_12_FONT_ID, text, 2, true, EpdFontFamily::BOLD);
  }
  const auto labels = input.mapLabels(tr(STR_BACK), failed ? tr(STR_RETRY) : "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}

}  // namespace kindle_connect
