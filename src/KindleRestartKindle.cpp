// Kindle, bare system: Settings > System > "Restart Kindle" (tools/build.py
// adds the row; kindleRestartKindle() in HalGPIO.cpp decides whether it is
// shown). After the confirmation the last frame is drawn here and the process
// exits with kindle_system::kKindleRestartExitStatus.

#include <GfxRenderer.h>
#include <HalDisplay.h>

#include "activities/RenderLock.h"
#include "fontIds.h"

void kindleRequestKindleRestart();  // Kindle HAL (HalGPIO.cpp): exit with status 13

// Drawn under the render lock, like the "Boot stock Kindle" frame;
// kindleRequestKindleRestart() freezes the panel before it is released, so
// the menu never repaints over it.
void kindleShowKindleRestartAndExit(GfxRenderer& renderer) {
  RenderLock lock;
  const int top = (renderer.getScreenHeight() - renderer.getLineHeight(UI_10_FONT_ID)) / 2;
  renderer.clearScreen();
  renderer.drawCenteredText(UI_10_FONT_ID, top, "Restarting the Kindle…", true, EpdFontFamily::BOLD);
  renderer.displayBuffer(HalDisplay::FULL_REFRESH);
  kindleRequestKindleRestart();
}
