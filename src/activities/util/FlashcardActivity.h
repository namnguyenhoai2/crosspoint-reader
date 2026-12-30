#pragma once

#include <WString.h>

#include <array>
#include <optional>

#include "LessonProgress.h"
#include "activities/Activity.h"

class FlashcardActivity final : public Activity {
 public:
  enum class Mode { Browse, Review, Practice };
  struct Face {
    enum class InsertKind { Image, Example, LegacyExample };
    struct Insert {
      size_t offset;  // Byte position in the face text.
      InsertKind kind;
    };

    String text;
    String image;
    String imageAlt;
    String example;
    std::array<Insert, 2> inserts{};
    size_t insertCount = 0;

    bool hasContent() const { return !text.isEmpty() || !image.isEmpty() || !example.isEmpty(); }
    bool addInsert(InsertKind kind) {
      if (insertCount == inserts.size()) return false;
      inserts[insertCount++] = {text.length(), kind};
      return true;
    }
  };
  struct Quiz {
    std::array<String, 4> choices;
    size_t correct = 0;
  };
  struct Counts {
    unsigned fresh = 0;
    unsigned learning = 0;
    unsigned review = 0;
    std::optional<lessonProgress::DailyUse> active;
  };
  struct Card {
    Counts counts;
    size_t browsePosition = 0;
    size_t browseTotal = 0;
    Face front;
    Face back;
    String ipa;
    String partOfSpeech;
    std::optional<Quiz> quiz;
  };

  FlashcardActivity(GfxRenderer& renderer, MappedInputManager& input, const std::string& root,
                    std::unique_ptr<Card> card, std::string ratingKey, bool lessonHasPrevious, bool lessonHasNext,
                    Mode mode = Mode::Browse, lessonProgress::Card studyCard = lessonProgress::Card::Review,
                    lessonProgress::StudyDay day = {},
                    lessonProgress::DailyUse dailyUse = lessonProgress::DailyUse::None);
  ~FlashcardActivity() override;

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool acceptsTiltToFlip() const override { return !card->quiz.has_value(); }

 private:
  enum class RatingStatus { Pending, Saved, SessionOnly, ClockUnavailable, WriteFailed };
  enum class NavigationKeys { Hidden, StudyCard, QuizAnswer };
  const std::string bookRoot;
  const std::unique_ptr<const Card> card;
  const std::string ratingKey;
  const bool lessonHasPrevious = false;
  const bool lessonHasNext = false;
  const Mode mode;
  const lessonProgress::Card studyCard;
  const lessonProgress::StudyDay day;
  const lessonProgress::DailyUse dailyUse;
  bool showingBack = false;
  bool canAnswer = false;
  NavigationKeys navigationKeys = NavigationKeys::Hidden;
  std::optional<size_t> chosenAnswer;
  std::optional<size_t> lastRating;
  std::unique_ptr<lessonProgress::Reader> ratingSearch;
  bool canRate = false;
  RatingStatus ratingStatus = RatingStatus::Pending;

  void moveCard(bool forward);
  void flipCard();
  std::string ratingLogPath() const;
  void startRatingSearch();
  void advanceRatingSearch();
  bool drawCard(const char*& rightHoldHint);
  int drawImage(const char* name, int centerX, int top, int maxWidth, int maxHeight, bool measureOnly);
  void drawSideHints(const char* rightHoldHint) const;
};
