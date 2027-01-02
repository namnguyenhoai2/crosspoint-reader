#pragma once

#include <WString.h>

#include <array>
#include <compare>
#include <optional>

#include "StudyText.h"
#include "activities/Activity.h"
#include "activities/UiListActivity.h"

struct InteractiveMarkdownLine {
  std::array<char, 513> local;
  std::unique_ptr<char[]> overflow;
  size_t capacity = local.size();

  char* data() { return overflow ? overflow.get() : local.data(); }
};

struct StudyCodeFence {
  size_t length = 0;
  char marker = '\0';
  uint8_t indent = 0;
};

struct StudyBrowseProgress {
  size_t fileSize = 0;
  size_t offset = 0;
  size_t position = 0;
  size_t total = 0;
  bool quiz = false;
};

class InteractiveBookIndexActivity final : public UiListActivity {
 public:
  InteractiveBookIndexActivity(GfxRenderer& renderer, MappedInputManager& input, std::string indexPath);
  static bool isBook(const std::string& path);
  enum class BookKind { Interactive, Flashcards, Quiz };
  static bool readTitle(const std::string& path, String& title, BookKind& kind);
  static std::string progressPathForIndex(const std::string& path);
  void onEnter() override;

 private:
  class ReviewActivity;
  class QuizTestActivity;
  enum class TestReturn { List, Overview, Chapter };
  struct Chapter {
    std::string id;
    String title;
    String source;
    String quiz;
    String cards;

    const String& reviewSource() const { return cards.isEmpty() ? source : cards; }
  };

  const std::string indexPath;
  const std::string root;
  std::string bookId;
  String title;
  std::unique_ptr<Chapter[]> chapters;
  size_t count = 0;
  bool flashcards = false;
  bool quizDeck = false;
  bool rateQuiz = false;
  bool browseQuizChapters = false;
  size_t quizChapterCount = 0;
  bool quizChaptersOnly = false;
  bool testHoldPending = false;

  std::string progressPath() const;
  const String& reviewSource(const Chapter& chapter) const;

  bool loadIndex();
  void openReview(std::optional<size_t> chapterIndex);
  void openStudyLimits(bool returnToOverview);
  void openChapter(size_t chapterIndex, bool returnToOverview);
  void openTest(std::optional<size_t> chapterIndex, TestReturn resume);
  int leadingRows() const;
  size_t quizChapterIndex(size_t row) const;
  bool canTestRow(int index) const;
  bool handleCustomInput() override;
  void drawFooter() override;
  int listCount() const override;
  const char* headerTitle() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
};

class InteractiveBookActivity final : public Activity {
 public:
  enum class Content : uint8_t { Chapter, Flashcards, Quiz };

  InteractiveBookActivity(GfxRenderer& renderer, MappedInputManager& input, std::string root, String path,
                          std::string chapterKey, Content contentType = Content::Chapter);

  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  struct Cursor {
    size_t offset = 0;
    StudyTextCursor text;
    StudyCodeFence fence{};
    bool afterListItem = false;
    bool indentedCode = false;
  };

  struct Paragraph {
    size_t offset;
    size_t nextOffset;
    size_t length;
  };

  struct Page {
    std::optional<Cursor> next;
    std::optional<size_t> interaction;
  };

  struct ReadingPosition {
    uint32_t offset = 0;
    uint32_t textOffset = 0;

    auto operator<=>(const ReadingPosition&) const = default;
  };

  const std::string root;
  const String path;
  const std::string chapterKey;
  const Content contentType;
  Cursor cursor;
  Page page;
  std::array<Cursor, 16> previousPages{};
  size_t previousCount = 0;
  bool interactionFailed = false;
  StudyBrowseProgress browseProgress;
  InteractiveMarkdownLine line;
  std::optional<Paragraph> loadedParagraph;
  ReadingPosition displayedPosition;
  ReadingPosition savedPosition;
  uint32_t sourceSize = 0;
  uint32_t sourceModified = 0;

  std::string readingPositionPath() const;
  static ReadingPosition positionOf(const Cursor& cursor);
  void loadReadingPosition();
  void saveReadingPosition();
  bool layoutPage(Cursor start, bool draw, Page& result);
  bool hasPreviousPage() const;
  bool movePage(bool forward);
  void openInteraction(size_t offset);
};
