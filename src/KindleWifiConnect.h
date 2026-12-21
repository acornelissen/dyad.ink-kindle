#pragma once
// Kindle, bare system: the "Connecting to Wi-Fi…" step that replaces the
// firmware's Wi-Fi picker (WifiSelectionActivity, patched in tools/build.py
// to call these instead of scanning, asking for passwords or touching its
// credential store). Every feature that opened the picker (OPDS, KOReader
// sync, fonts, plugins, clock sync, ...) gets this step instead and goes on
// exactly where the picker would have returned "connected".
//
// The step asks for the reader's link (KindleLink.h) for the screen it was
// opened from, shows the elapsed seconds while the helper joins, and on a
// failure "Failed: <reason>" (or, with no saved network, where to add one);
// Back cancels (the link is released), Confirm or a tap tries again.
// Without a trusted helper (CPK_NETWORK=1, link managed outside CrossPoint)
// it only checks for an address. Main loop, one step at a time.

class GfxRenderer;
class MappedInputManager;

namespace kindle_connect {

enum class Step { Waiting, Redraw, Connected, Cancelled };

void enter();
Step loop(MappedInputManager& input);
void render(GfxRenderer& renderer, MappedInputManager& input);
// The step closes (any way): a request still pending is released.
void exit();

}  // namespace kindle_connect
