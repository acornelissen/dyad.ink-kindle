// Dyadell's Archivo faces: see KindleDyadellFonts.h.
#include "KindleDyadellFonts.h"

#include <EpdFont.h>
#include <EpdFontFamily.h>
#include <GfxRenderer.h>
#include <Logging.h>
#include <builtinFonts/archivo_10_bold.h>
#include <builtinFonts/archivo_10_regular.h>
#include <builtinFonts/archivo_11_medium.h>
#include <builtinFonts/archivo_11_regular.h>
#include <builtinFonts/archivo_15_light.h>
#include <builtinFonts/archivo_7_label.h>
#include <builtinFonts/archivo_8_bold.h>
#include <builtinFonts/archivo_8_regular.h>

#include "CrossPointSettings.h"
#include "SdCardFontSystem.h"
#include "activities/RenderLock.h"
#include "dyadink/DyadellFonts.h"
#include "fontIds.h"

// main.cpp's globals: the renderer, the font system and the Ubuntu UI faces.
extern GfxRenderer renderer;
extern SdCardFontSystem sdFontSystem;
extern EpdFontFamily smallFontFamily;
extern EpdFontFamily ui10FontFamily;
extern EpdFontFamily ui12FontFamily;

namespace {
// The same weights dyad.ink's main.cpp gives each slot.
EpdFont smallRegular(&archivo_8_regular);
EpdFont smallBold(&archivo_8_bold);
EpdFontFamily smallFamily(8, &smallRegular, &smallBold);
EpdFont ui10Regular(&archivo_10_regular);
EpdFont ui10Bold(&archivo_10_bold);
EpdFontFamily ui10Family(10, &ui10Regular, &ui10Bold);
EpdFont ui12Regular(&archivo_11_regular);
EpdFont ui12Bold(&archivo_11_medium);
EpdFontFamily ui12Family(11, &ui12Regular, &ui12Bold);
EpdFont labelFont(&archivo_7_label);
EpdFontFamily labelFamily(7, &labelFont);
EpdFont titleFont(&archivo_15_light);
EpdFontFamily titleFamily(15, &titleFont);

bool begun = false;
bool wanted = false;   // the theme is Dyadell
bool applied = false;  // the UI slots hold Archivo

void bindBuiltins(const bool dyadell) {
  if (dyadell) {
    sdFontSystem.kindleSetBuiltinUiFonts(smallFamily, ui10Family, ui12Family);
  } else {
    sdFontSystem.kindleSetBuiltinUiFonts(smallFontFamily, ui10FontFamily, ui12FontFamily);
  }
  applied = dyadell;
}
}  // namespace

void kindleDyadellFontsBegin() {
  renderer.insertFont(DYADELL_LABEL_FONT_ID, labelFamily);
  renderer.insertFont(DYADELL_TITLE_FONT_ID, titleFamily);
  // begin() binds the saved UI font (or these built-ins) once settings load.
  if (wanted) {
    sdFontSystem.begin(renderer, smallFamily, ui10Family, ui12Family);
  } else {
    sdFontSystem.begin(renderer, smallFontFamily, ui10FontFamily, ui12FontFamily);
  }
  applied = wanted;
  begun = true;
}

void kindleDyadellFontsWanted(const bool dyadell) { wanted = dyadell; }

bool kindleDyadellFontsPoll() {
  if (!begun || wanted == applied) return false;
  RenderLock lock(RenderLock::Mode::Try);
  if (!lock.ownsLock()) return false;  // drawing now; next loop
  bindBuiltins(wanted);
  // Rebinds the saved UI font over the new fallbacks, or the built-ins.
  sdFontSystem.applyUiFont(renderer, SETTINGS.uiFontFamilyName);
  LOG_DBG("UI", "UI faces: %s", applied ? "Archivo" : "built-in");
  return true;
}

int kindleDyadellLabelFontId() { return applied ? DYADELL_LABEL_FONT_ID : SMALL_FONT_ID; }

int kindleDyadellTitleFontId() { return applied ? DYADELL_TITLE_FONT_ID : 0; }
