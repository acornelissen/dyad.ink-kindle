#pragma once
// Kindle: the footnote popup (plan step 9). A sheet over the bottom of the
// page with the note's text, from dyad.ink's NoteText (copied unchanged to
// dyadink/src/dyadink/, which bounds everything read from the book), and two
// buttons: "Go to note" (the old jump) and "Close". A tap outside the sheet,
// or Back, closes it. The reader glue is KindleReaderNote.cpp.

#include <string>
#include <vector>

#include "activities/Activity.h"

class KindleNoteActivity final : public Activity {
 public:
  // `heading` and `text` come from the book: drawn, never logged.
  KindleNoteActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string heading, std::string text)
      : Activity("KindleNote", renderer, mappedInput), heading(std::move(heading)), text(std::move(text)) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  void close(bool goToNote);

  std::string heading;
  std::string text;
  // Laid out in render(): the sheet and its two buttons, logical pixels.
  struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
  };
  Box sheet, goButton, closeButton;
};
