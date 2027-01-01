#pragma once

#include <WString.h>

#include <array>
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

class InteractiveBookIndexActivity final : public UiListActivity {
 public:
  InteractiveBookIndexActivity(GfxRenderer& renderer, MappedInputManager& input, std::string indexPath);
  static bool isBook(const std::string& path);
  static bool readTitle(const std::string& path, String& title, bool& flashcards);
  static std::string progressPathForIndex(const std::string& path);
  void onEnter() override;

 private:
  class ReviewActivity;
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

  bool loadIndex();
  void openReview(std::optional<size_t> chapterIndex);
  void openStudyLimits(bool returnToOverview);
  void openChapter(size_t chapterIndex, bool returnToOverview);
  int listCount() const override;
  const char* headerTitle() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
};

class InteractiveBookActivity final : public Activity {
 public:
  enum class Content : uint8_t { Chapter, Flashcards, Quiz };

  InteractiveBookActivity(GfxRenderer& renderer, MappedInputManager& input, std::string root, String path,
                          std::string chapterKey, Content contentType = Content::Chapter);

  void onEnter() override;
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

  const std::string root;
  const String path;
  const std::string chapterKey;
  const Content contentType;
  Cursor cursor;
  Page page;
  std::array<Cursor, 16> previousPages{};
  size_t previousCount = 0;
  bool interactionFailed = false;
  InteractiveMarkdownLine line;
  std::optional<Paragraph> loadedParagraph;

  bool layoutPage(Cursor start, bool draw, Page& result);
  bool hasPreviousPage() const;
  bool movePage(bool forward);
  void openInteraction(size_t offset);
};
