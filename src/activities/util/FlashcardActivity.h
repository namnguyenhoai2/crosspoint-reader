#pragma once

#include <cstdint>
#include <optional>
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
  enum class RatingStatus { Pending, Saved, WriteFailed };
  enum class NavigationKeys { Hidden, StudyFront, QuizAnswer };
  static constexpr size_t MAX_LINE_BYTES = 1024;
  const std::string deckPath;
  char line[MAX_LINE_BYTES + 1];
  uint32_t offset = 0;
  bool showingBack = false;
  bool canAnswer = false;
  NavigationKeys navigationKeys = NavigationKeys::Hidden;
  std::optional<size_t> chosenAnswer;
  std::optional<uint32_t> rateableCardId;
  RatingStatus ratingStatus = RatingStatus::Pending;

  void moveCard(bool forward);
  void flipCard();
  bool saveRating(uint32_t id, size_t position) const;
  bool drawCard(bool& hasNext, const char*& rightHoldHint);
  int drawImage(const char* name, int centerX, int top, int maxWidth, int maxHeight);
  void drawSideHints(bool hasNext, const char* rightHoldHint) const;
};
