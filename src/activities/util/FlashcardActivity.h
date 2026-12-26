#pragma once

#include <array>
#include <optional>

#include "activities/Activity.h"

class FlashcardActivity final : public Activity {
 public:
  struct Face {
    std::string text;
    std::string image;
  };
  struct Quiz {
    std::array<std::string, 4> choices;
    size_t correct = 0;
  };
  struct Card {
    Face front;
    Face back;
    std::string ipa;
    std::string example;
    std::optional<Quiz> quiz;
  };

  FlashcardActivity(GfxRenderer& renderer, MappedInputManager& input, const std::string& path,
                    std::unique_ptr<Card> card, std::string ratingKey, bool lessonHasPrevious, bool lessonHasNext);

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class RatingStatus { Pending, Saved, WriteFailed };
  enum class NavigationKeys { Hidden, StudyFront, QuizAnswer };
  const std::string bookPath;
  const std::unique_ptr<const Card> card;
  const std::string ratingKey;
  const bool lessonHasPrevious = false;
  const bool lessonHasNext = false;
  bool showingBack = false;
  bool canAnswer = false;
  NavigationKeys navigationKeys = NavigationKeys::Hidden;
  std::optional<size_t> chosenAnswer;
  bool canRate = false;
  RatingStatus ratingStatus = RatingStatus::Pending;

  void moveCard(bool forward);
  void flipCard();
  bool saveRating(size_t position) const;
  bool drawCard(const char*& rightHoldHint);
  int drawImage(const char* name, int centerX, int top, int maxWidth, int maxHeight);
  void drawSideHints(const char* rightHoldHint) const;
};
