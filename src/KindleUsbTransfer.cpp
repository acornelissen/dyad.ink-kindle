// Kindle, bare system: Home > "USB transfer" (tools/build.py adds the row;
// kindleUsbTransfer() in HalGPIO.cpp decides whether it is shown). After the
// confirmation the last frame is drawn here and the process exits with
// kindle_system::kUsbTransferExitStatus.

#include <GfxRenderer.h>
#include <HalDisplay.h>

#include <string>
#include <vector>

#include "activities/RenderLock.h"
#include "fontIds.h"

void kindleRequestUsbTransfer();  // Kindle HAL (HalGPIO.cpp): exit with status 12

// Drawn under the render lock; kindleRequestUsbTransfer() freezes the panel
// before it is released, so the Home screen never repaints over it.
void kindleShowUsbTransferAndExit(GfxRenderer& renderer) {
  RenderLock lock;
  const int margin = renderer.getScreenWidth() / 10;
  const int maxWidth = renderer.getScreenWidth() - 2 * margin;
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int bodyH = renderer.getLineHeight(UI_10_FONT_ID);

  std::vector<std::string> lines = renderer.wrappedText(
      UI_10_FONT_ID, "Connect the Kindle to a computer and copy your books.", maxWidth, 3);
  const std::vector<std::string> eject = renderer.wrappedText(
      UI_10_FONT_ID, "Then eject it on the computer. The Kindle restarts by itself.", maxWidth, 3);
  lines.insert(lines.end(), eject.begin(), eject.end());

  const int gap = bodyH / 2;
  const int blockH = titleH + gap + bodyH * static_cast<int>(lines.size());
  int y = (renderer.getScreenHeight() - blockH) / 2;
  renderer.clearScreen();
  renderer.drawCenteredText(UI_12_FONT_ID, y, "USB transfer", true, EpdFontFamily::BOLD);
  y += titleH + gap;
  for (const std::string& line : lines) {
    renderer.drawCenteredText(UI_10_FONT_ID, y, line.c_str());
    y += bodyH;
  }
  renderer.displayBuffer(HalDisplay::FULL_REFRESH);
  kindleRequestUsbTransfer();
}
