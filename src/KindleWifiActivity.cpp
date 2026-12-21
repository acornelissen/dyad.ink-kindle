// Kindle, bare system: Settings > System > Maintenance > "Wi-Fi networks"
// (see the header and the helper contract in KindleWifi.h).
//
// Log lines carry the step and counts only: never a network name, the
// password or an address; a failure reason goes through the log scrubber
// and has every network name it may repeat cut out.

#include "KindleWifiActivity.h"

#include <Memory.h>

#include <cstdio>
#include <cstdlib>
#include <utility>
#include <variant>

#include "KindleMaint.h"
#include "KindleMaintAccess.h"
#include "KindlePrivacy.h"
#include "KindleSystem.h"
#include "MappedInputManager.h"
#include "activities/ActivityResult.h"
#include "activities/RenderLock.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;
using kindle_wifi::Op;
using kindle_wifi::Row;

namespace {

// While busy, the elapsed time on screen moves on every this many seconds
// (as the Maintenance screen's "Connecting" line).
constexpr long kTickSec = 5;

// The one helper run (one screen at a time; also reached by stopHelper()).
kindle_wifi::Run helperRun;

const char* command() {
  const char* cmd = std::getenv("CPK_WIFI_CMD");
  return kindle_system::bare() && cmd && *cmd ? cmd : nullptr;
}

// Signal 0..100 as bars, like the firmware's Wi-Fi list.
const char* bars(int signal) {
  if (signal >= 75) return "||||";
  if (signal >= 50) return "|||";
  if (signal >= 25) return "||";
  return "|";
}

}  // namespace

namespace kindle_wifi {

bool available() {
  static bool logged = false;
  const char* cmd = command();
  if (!cmd) return false;
  if (kindle_maint::commandTrusted(cmd)) return true;
  if (!logged) {
    logged = true;
    std::fprintf(stderr, "[kindle] wifi: helper not trusted\n");
  }
  return false;
}

void stopHelper(const char* why) {
  if (!helperRun.running()) return;
  stop(helperRun);
  std::fprintf(stderr, "[kindle] wifi: helper stopped (%s)\n", why);
}

}  // namespace kindle_wifi

void KindleWifiActivity::onEnter() {
  UiListActivity::onEnter();
  rebuild();
  startScan();
}

void KindleWifiActivity::onExit() {
  // Back, Home or sleep while a run goes on: it is killed, not left behind.
  // A killed add or forget may or may not have changed the saved networks;
  // the next visit lists them again.
  kindle_wifi::stopHelper("left the screen");
  UiListActivity::onExit();
}

bool KindleWifiActivity::preventAutoSleep() { return helperRun.running(); }

bool KindleWifiActivity::maintenanceAccessBusy() {
  const kindle_maint::State s = kindle_maint::view().state;
  return s == kindle_maint::State::Starting || s == kindle_maint::State::On || s == kindle_maint::State::Stopping;
}

void KindleWifiActivity::setStatus(const std::string& text) {
  status = text;
  rebuild();
  requestUpdate();
}

bool KindleWifiActivity::launch(Op op, std::string& input) {
  const char* cmd = command();
  if (!cmd || !kindle_maint::commandTrusted(cmd)) {
    kindle_wifi::secureWipe(input);
    std::fprintf(stderr, "[kindle] wifi: helper not trusted\n");
    return false;
  }
  if (!kindle_wifi::start(cmd, op, input, helperRun)) {
    std::fprintf(stderr, "[kindle] wifi: %s failed (could not start the helper)\n", kindle_wifi::opArg(op));
    return false;
  }
  return true;
}

void KindleWifiActivity::startScan() {
  if (busy != Busy::None) return;
  if (maintenanceAccessBusy()) {
    setStatus("Switch Maintenance access off first");
    return;
  }
  busy = Busy::Scanning;
  busySinceMs = kindle_maint::nowMs();
  firstFailure.clear();
  status.clear();
  builtTick = -1;
  std::string none;
  if (!launch(Op::List, none)) {
    // No point running scan through a helper that cannot run.
    busy = Busy::None;
    setStatus("Failed: helper not trusted");
    return;
  }
  hasPendingNext = true;
  pendingNext = Op::Scan;
  rebuild();
  requestUpdate();
}

void KindleWifiActivity::startAdd(const std::string& ssid, std::string& password) {
  std::string input;
  kindle_wifi::buildAddInput(ssid, password, input);
  kindle_wifi::secureWipe(password);
  targetName = ssid;
  busy = Busy::Joining;
  busySinceMs = kindle_maint::nowMs();
  builtTick = -1;
  status.clear();
  const bool started = launch(Op::Add, input);  // wipes input whatever happens
  if (!started) {
    busy = Busy::None;
    setStatus("Failed: could not start the helper");
    return;
  }
  rebuild();
  requestUpdate();
}

void KindleWifiActivity::startForget(const std::string& ssid) {
  std::string input;
  kindle_wifi::buildForgetInput(ssid, input);
  targetName = ssid;
  busy = Busy::Forgetting;
  busySinceMs = kindle_maint::nowMs();
  builtTick = -1;
  status.clear();
  if (!launch(Op::Forget, input)) {
    busy = Busy::None;
    setStatus("Failed: could not start the helper");
    return;
  }
  rebuild();
  requestUpdate();
}

namespace {

// A reason fit for crosspoint.log: scrubbed (addresses), and any network
// name it repeats cut out (the helper's reason is free text).
std::string logReason(const std::string& reason, const std::vector<std::string>& names) {
  std::string line = reason;
  kindle_privacy::scrubLogLine(line);
  for (const std::string& n : names) {
    if (n.size() < 3) continue;  // too short to cut out without mangling the text
    for (size_t at = line.find(n); at != std::string::npos; at = line.find(n, at + 9))
      line.replace(at, n.size(), "<network>");
  }
  return line;
}

}  // namespace

void KindleWifiActivity::finished(const kindle_wifi::Result& r) {
  const Op op = helperRun.op;
  std::vector<std::string> names = saved;
  for (const auto& n : lastScan) names.push_back(n.ssid);
  names.push_back(targetName);
  auto logFailed = [&](const char* what) {
    std::fprintf(stderr, "[kindle] wifi: %s failed (%s)\n", what, logReason(r.reason, names).c_str());
  };

  switch (op) {
    case Op::List:
      if (r.ok) {
        std::fprintf(stderr, "[kindle] wifi: list ok (%zu saved)\n", r.saved.size());
      } else {
        logFailed("list");
      }
      {
        RenderLock lock;
        if (r.ok) saved = r.saved;
      }
      if (busy == Busy::Scanning && hasPendingNext) {
        hasPendingNext = false;
        if (!r.ok) firstFailure = r.reason;
        std::string none;
        if (launch(pendingNext, none)) {
          rebuild();
          requestUpdate();
          return;
        }
        if (firstFailure.empty()) firstFailure = "could not start the helper";
        busy = Busy::None;
        setStatus("Failed: " + firstFailure);
        return;
      }
      // Busy::Refreshing after add or forget: the outcome line stays.
      busy = Busy::None;
      rebuild();
      requestUpdate();
      return;

    case Op::Scan: {
      if (r.ok) {
        std::fprintf(stderr, "[kindle] wifi: scan ok (%zu networks)\n", r.networks.size());
      } else {
        logFailed("scan");
      }
      {
        RenderLock lock;
        if (r.ok) {
          lastScan = r.networks;
          scanned = true;
        }
      }
      busy = Busy::None;
      std::string text;
      if (!firstFailure.empty())
        text = "Failed: " + firstFailure;
      else if (!r.ok)
        text = "Failed: " + r.reason;
      else if (r.networks.empty() && saved.empty())
        text = "No networks found";
      setStatus(text);
      return;
    }

    case Op::Add:
    case Op::Forget: {
      const bool add = op == Op::Add;
      if (!r.ok) {
        logFailed(add ? "add" : "forget");
        busy = Busy::None;
        setStatus("Failed: " + r.reason);
        return;
      }
      std::fprintf(stderr, "[kindle] wifi: %s ok\n", add ? "add" : "forget");
      {
        // Shown at once, whatever the list run below says.
        RenderLock lock;
        auto it = std::find(saved.begin(), saved.end(), targetName);
        if (add && it == saved.end()) saved.push_back(targetName);
        if (!add && it != saved.end()) saved.erase(it);
        for (auto& n : lastScan)
          if (n.ssid == targetName) n.saved = add;
      }
      status = add ? "Saved" : "Forgotten";
      busy = Busy::Refreshing;
      std::string none;
      if (!launch(Op::List, none)) busy = Busy::None;
      rebuild();
      requestUpdate();
      return;
    }
  }
}

void KindleWifiActivity::loop() {
  UiListActivity::loop();
  if (helperRun.running()) {
    int exitStatus = -1;
    if (kindle_wifi::poll(helperRun, exitStatus)) {
      finished(kindle_wifi::judge(helperRun.op, false, exitStatus, helperRun.out.lines, helperRun.out.overflow));
    } else if (kindle_maint::nowMs() - helperRun.startedMs >= kindle_wifi::timeoutMs(helperRun.op)) {
      kindle_wifi::stop(helperRun);
      finished(kindle_wifi::judge(helperRun.op, true, -1, helperRun.out.lines, helperRun.out.overflow));
    }
  }
  if (busy != Busy::None && busy != Busy::Refreshing) {
    const long tick = (kindle_maint::nowMs() - busySinceMs) / 1000 / kTickSec;
    if (tick != builtTick) {
      rebuild();
      requestUpdate();
    }
  }
}

void KindleWifiActivity::activateIndex(const int index) {
  nav.selected = index;
  if (busy != Busy::None) return;  // one run at a time; rows are greyed meanwhile
  if (index < firstRowItem || index >= static_cast<int>(items.size())) return;
  const int rowIndex = index - firstRowItem;
  if (rowIndex == static_cast<int>(rows.size())) {  // "Scan again"
    startScan();
    return;
  }
  if (rowIndex > static_cast<int>(rows.size())) return;
  if (maintenanceAccessBusy()) {
    setStatus("Switch Maintenance access off first");
    return;
  }
  app.clearTapFlash();
  const Row row = rows[rowIndex];
  if (row.kind != Row::Kind::New) {
    confirmForget(row.ssid);
  } else if (row.secured) {
    askPassword(row.ssid);
  } else {
    confirmJoinOpen(row.ssid);
  }
}

void KindleWifiActivity::askPassword(const std::string& ssid) {
  // Masked like every password field in the firmware (InputType::Password:
  // '*' but the character just typed; "[abc]" shows it all). 63 = the WPA
  // passphrase maximum, so the keyboard refuses a 64th character.
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, kindle_wifi::displayName(ssid), "",
                                                           kindle_wifi::kMaxPassphrase, InputType::Password);
  if (!keyboard) return;
  startActivityForResult(std::move(keyboard), [this, ssid](const ActivityResult& result) {
    if (result.isCancelled) return;
    const auto* typed = std::get_if<KeyboardResult>(&result.data);
    if (!typed) return;
    // The result object is the activity manager's own non-const local
    // (ActivityManager::loop pendingResult), handed over as const&: writing
    // to it is defined. The keyboard passes the text in one heap buffer
    // (tools/build.py patch), so wiping it here wipes the only copy left.
    onPassword(const_cast<std::string&>(typed->text), ssid);
  });
}

void KindleWifiActivity::onPassword(std::string& password, const std::string& ssid) {
  if (!kindle_wifi::passphraseOk(password)) {
    kindle_wifi::secureWipe(password);
    setStatus("Password must be 8 to 63 characters");
    return;
  }
  if (maintenanceAccessBusy()) {
    kindle_wifi::secureWipe(password);
    setStatus("Switch Maintenance access off first");
    return;
  }
  startAdd(ssid, password);  // wipes it
}

void KindleWifiActivity::confirmJoinOpen(const std::string& ssid) {
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, "Join " + kindle_wifi::displayName(ssid) + "?", "This network has no password.", "Cancel",
      "Join");
  if (!confirm) return;
  startActivityForResult(std::move(confirm), [this, ssid](const ActivityResult& result) {
    if (result.isCancelled || busy != Busy::None) return;
    std::string none;
    startAdd(ssid, none);
  });
}

void KindleWifiActivity::confirmForget(const std::string& ssid) {
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, "Forget " + kindle_wifi::displayName(ssid) + "?",
      "Maintenance access will no longer join this network.", "Cancel", "Forget");
  if (!confirm) return;
  startActivityForResult(std::move(confirm), [this, ssid](const ActivityResult& result) {
    if (result.isCancelled || busy != Busy::None) return;
    startForget(ssid);
  });
}

void KindleWifiActivity::rebuild() {
  std::string line;
  const long elapsedSec = (kindle_maint::nowMs() - busySinceMs) / 1000;
  const char* busyText = nullptr;
  switch (busy) {
    case Busy::Scanning:
      busyText = "Scanning…";
      break;
    case Busy::Joining:
      busyText = "Joining…";
      break;
    case Busy::Forgetting:
      busyText = "Forgetting…";
      break;
    case Busy::None:
    case Busy::Refreshing:
      break;
  }
  if (busyText) {
    line = busyText;
    if (elapsedSec >= kTickSec) line += " " + std::to_string(elapsedSec) + " s";
    builtTick = elapsedSec / kTickSec;
  } else {
    line = status;
  }

  RenderLock lock;
  // Keep the selection (page-key navigation) on the same network or on
  // "Scan again" when the status row comes or goes or the order changes.
  const int oldSelected = nav.selected - firstRowItem;
  const bool selectedAgain = !rows.empty() && oldSelected == static_cast<int>(rows.size());
  const std::string selectedSsid =
      oldSelected >= 0 && oldSelected < static_cast<int>(rows.size()) ? rows[oldSelected].ssid : std::string();
  shownStatus = line;
  rows = kindle_wifi::buildRows(saved, lastScan);
  labels.clear();
  subtitles.clear();
  values.clear();
  for (const Row& row : rows) {
    labels.push_back(kindle_wifi::displayName(row.ssid));
    switch (row.kind) {
      case Row::Kind::SavedInRange:
        subtitles.push_back(row.secured ? "Saved" : "Saved, no password");
        values.push_back(bars(row.signal));
        break;
      case Row::Kind::SavedAway:
        // Before the first scan answer nothing is known about range.
        subtitles.push_back(scanned ? "Saved, not in range" : "Saved");
        values.push_back("");
        break;
      case Row::Kind::New:
        subtitles.push_back(row.secured ? "Secured" : "Open, no password");
        values.push_back(bars(row.signal));
        break;
    }
  }
  // Pointers into labels/subtitles/values: taken only now that they are built.
  items.clear();
  const bool enabled = busy == Busy::None;
  if (!shownStatus.empty()) {
    fui::ListItem head;
    head.label = shownStatus.c_str();
    head.isHeader = true;
    head.enabled = false;
    items.push_back(head);
  }
  firstRowItem = static_cast<int>(items.size());
  for (size_t i = 0; i < rows.size(); ++i) {
    fui::ListItem item;
    item.label = labels[i].c_str();
    item.subtitle = subtitles[i].c_str();
    if (!values[i].empty()) item.value = values[i].c_str();
    item.actionValue = static_cast<int16_t>(items.size());
    item.enabled = enabled;
    items.push_back(item);
  }
  fui::ListItem again;
  again.label = "Scan again";
  again.actionValue = static_cast<int16_t>(items.size());
  again.enabled = enabled;
  items.push_back(again);

  int selected = firstRowItem;
  if (selectedAgain) selected = static_cast<int>(items.size()) - 1;
  for (size_t i = 0; i < rows.size() && !selectedSsid.empty(); ++i)
    if (rows[i].ssid == selectedSsid) selected = firstRowItem + static_cast<int>(i);
  nav.selected = selected;
}

void KindleWifiActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = items.data();
  props.count = static_cast<uint16_t>(items.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  props.labelText = mappedInput.hasTouch() ? screen.theme().bodyText : screen.theme().smallText;
  props.labelText.maxLines = 2;
  props.valueInset = 8;  // air between the signal bars and the row edge
  props.balanceWrappedLabelWithValue = false;
  syncListViewport(screen, props);
  screen.list(props);
}
