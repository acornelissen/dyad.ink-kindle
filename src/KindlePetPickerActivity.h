#pragma once
// Kindle: the Home pet picker (dyad.ink PetPickerActivity, 04994b31, on one
// panel). Rows No pet, Howard, Bernard, Benny; the chosen one marked. Under
// the list, the focused pet's card: portrait, kind, hours, its two moves
// with what they counted, days together, mood and time read together.
// Opened by Settings > Display > "Home pet" and by tapping the pet on Home.

#include <GfxRenderer.h>

#include "activities/UiListActivity.h"

class MappedInputManager;

class KindlePetPickerActivity final : public UiListActivity {
 public:
  KindlePetPickerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("KindlePetPicker", renderer, mappedInput) {}

  void onEnter() override;

 private:
  static constexpr int kRows = 4;
  int listCount() const override { return kRows; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override { return "Home pet"; }
  void drawFooter() override;

  void buildRows();
  freeink::ui::ListItem rowItems[kRows]{};
  int listBottom = 0;
};
