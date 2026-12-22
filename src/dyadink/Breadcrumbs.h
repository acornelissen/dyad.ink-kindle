#pragma once

#include <string>

// dip-7cg.55: Dyadell's breadcrumb names the screen you came from, so you know
// where Back lands. The titles follow the activity stack: ActivityManager calls
// push/pop/reset as it moves; the header records each screen's own title.
namespace breadcrumbs {

void push();
void pop();
void reset(bool home);  // a replace; the new screen's parent is Home unless it is Home

void noteTitle(const char* title);  // the drawing screen's own title
const std::string& parent();        // empty: no breadcrumb
const std::string& current();

// A full-screen list over a screen (the option popup): its breadcrumb is that
// screen, and its own title is not that screen's.
void beginOverlay();
void endOverlay();

}  // namespace breadcrumbs
