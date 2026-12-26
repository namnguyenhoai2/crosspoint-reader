#pragma once

#include <cstdint>
#include <string_view>

#include "activities/Activity.h"

class FlashcardActivity final : public Activity {
 public:
  FlashcardActivity(GfxRenderer& renderer, MappedInputManager& input, const std::string& path);
  static bool isDeck(std::string_view name) { return name == "cards.jsonl"; }

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  static constexpr size_t MAX_LINE_BYTES = 1024;
  const std::string deckPath;
  char line[MAX_LINE_BYTES + 1];
  uint32_t offset = 0;
  bool showingBack = false;

  void moveCard(bool forward);
  bool drawCard();
  bool drawImage(const char* name, int top, int maxHeight);
};
