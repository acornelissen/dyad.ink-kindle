// Dyadell's Archivo faces: see KindleDyadellFonts.h.
#include "KindleDyadellFonts.h"

#include <EpdFont.h>
#include <EpdFontFamily.h>
#include <GfxRenderer.h>
#include <Logging.h>
#include "CrossPointSettings.h"
#include "KindleGeometry.h"
#include "SdCardFontSystem.h"
#include "activities/RenderLock.h"
#include "dyadink/DyadellFonts.h"
#include "fontIds.h"
#include "fonts/kindle_archivo_10_500.h"
#include "fonts/kindle_archivo_10_700.h"
#include "fonts/kindle_archivo_11_500.h"
#include "fonts/kindle_archivo_11_700.h"
#include "fonts/kindle_archivo_12_500.h"
#include "fonts/kindle_archivo_12_600.h"
#include "fonts/kindle_archivo_12_700.h"
#include "fonts/kindle_archivo_13_600.h"
#include "fonts/kindle_archivo_13_700.h"
#include "fonts/kindle_archivo_15_300.h"
#include "fonts/kindle_archivo_17_300.h"
#include "fonts/kindle_archivo_7_600.h"
#include "fonts/kindle_archivo_8_700.h"
#include "fonts/kindle_archivo_9_500.h"
#include "fonts/kindle_archivo_9_700.h"

// main.cpp's globals: the renderer, the font system and the Ubuntu UI faces.
extern GfxRenderer renderer;
extern SdCardFontSystem sdFontSystem;
extern EpdFontFamily smallFontFamily;
extern EpdFontFamily ui10FontFamily;
extern EpdFontFamily ui12FontFamily;

namespace {
// One set of Archivo faces (tools/make_dyadell_faces.py, sizes and weights
// in docs/dyadell-type-audit.md): small, help lines and values (ui10), row
// labels (ui12, whose regular is 600 so labels outweigh their help lines),
// the label and the title face.
struct FaceSet {
  EpdFont smallRegular, smallBold, ui10Regular, ui10Bold, ui12Regular, ui12Bold, label, title;
  EpdFontFamily small, ui10, ui12, labelFamily, titleFamily;
  FaceSet(const uint16_t (&pt)[5], const EpdFontData* sr, const EpdFontData* sb, const EpdFontData* hr,
          const EpdFontData* hb, const EpdFontData* rr, const EpdFontData* rb, const EpdFontData* l,
          const EpdFontData* t)
      : smallRegular(sr), smallBold(sb), ui10Regular(hr), ui10Bold(hb), ui12Regular(rr), ui12Bold(rb), label(l),
        title(t), small(pt[0], &smallRegular, &smallBold), ui10(pt[1], &ui10Regular, &ui10Bold),
        ui12(pt[2], &ui12Regular, &ui12Bold), labelFamily(pt[3], &label), titleFamily(pt[4], &title) {}
};

// Points of small, ui10, ui12, label, title.
constexpr uint16_t kStandardPt[5] = {9, 11, 12, 7, 15};
constexpr uint16_t kLargePt[5] = {10, 12, 13, 8, 17};
// Capitals at least dyad.ink's (label 10, small 12, help 15, row 16, title 22 px).
FaceSet standardFaces(kStandardPt, &kindle_archivo_9_500, &kindle_archivo_9_700, &kindle_archivo_11_500,
                      &kindle_archivo_11_700, &kindle_archivo_12_600, &kindle_archivo_12_700, &kindle_archivo_7_600,
                      &kindle_archivo_15_300);
// About 1.1x those, for a panel drawn smaller than the Xteink X4 dyad.ink
// was made for (the PW3 at its default 125%).
FaceSet largeFaces(kLargePt, &kindle_archivo_10_500, &kindle_archivo_10_700, &kindle_archivo_12_500,
                   &kindle_archivo_12_700, &kindle_archivo_13_600, &kindle_archivo_13_700, &kindle_archivo_8_700,
                   &kindle_archivo_17_300);

// The X4 draws 0.117 mm a pixel; a 300 ppi panel under 138% draws smaller.
constexpr uint16_t kLargeBelowZoom = 138;

FaceSet& faces() {
  static FaceSet& set = kindle_geometry::get().zoomPercent < kLargeBelowZoom ? largeFaces : standardFaces;
  return set;
}

bool begun = false;
bool wanted = false;   // the theme is Dyadell
bool applied = false;  // the UI slots hold Archivo

void bindBuiltins(const bool dyadell) {
  if (dyadell) {
    sdFontSystem.kindleSetBuiltinUiFonts(faces().small, faces().ui10, faces().ui12);
  } else {
    sdFontSystem.kindleSetBuiltinUiFonts(smallFontFamily, ui10FontFamily, ui12FontFamily);
  }
  applied = dyadell;
}
}  // namespace

void kindleDyadellFontsBegin() {
  renderer.insertFont(DYADELL_LABEL_FONT_ID, faces().labelFamily);
  renderer.insertFont(DYADELL_TITLE_FONT_ID, faces().titleFamily);
  LOG_DBG("UI", "Archivo faces: %s", &faces() == &largeFaces ? "large" : "standard");
  // begin() binds the saved UI font (or these built-ins) once settings load.
  if (wanted) {
    sdFontSystem.begin(renderer, faces().small, faces().ui10, faces().ui12);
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
