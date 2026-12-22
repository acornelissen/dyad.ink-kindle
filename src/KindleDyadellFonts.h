#pragma once

// Dyadell's Archivo faces (plan step 12 part 2). dyad.ink's built-in Archivo
// fonts (copied unchanged from dyad.ink cb0e4d66 under dyadink/lib/EpdFont/,
// put into the mirror by MIRROR_ADDS) take the three UI font slots while
// Dyadell is the theme, and add the label and title faces. A UI font chosen
// from the storage still wins: SdCardFontSystem binds it over these, with
// them as its fallback, as it does over the Ubuntu faces.
//
// The whole UI is drawn at logical size and the frame is scaled to the panel,
// so a TrueType Archivo would draw no sharper than these.

// main.cpp patch, in place of sdFontSystem.begin(): registers the label and
// title faces and starts the font system with the UI set for the theme
// chosen so far.
void kindleDyadellFontsBegin();

// UITheme.cpp patch: the theme just chosen. Only records it; the swap
// happens in kindleDyadellFontsPoll(), under the render lock.
void kindleDyadellFontsWanted(bool dyadell);

// ActivityManager.cpp patch, each loop: swaps the UI set when the theme
// changed. Returns true when it did (the caller refreshes the tokens and
// asks for a repaint).
bool kindleDyadellFontsPoll();

// The font for labels: tracked capitals in the breadcrumb and group labels.
// Archivo's label face under Dyadell, else the small UI font.
int kindleDyadellLabelFontId();

// Archivo's light title face under Dyadell, else 0.
int kindleDyadellTitleFontId();
