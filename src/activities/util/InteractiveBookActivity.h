#pragma once

#include <array>
#include <optional>

#include "activities/Activity.h"
#include "activities/UiListActivity.h"

class InteractiveBookIndexActivity final : public UiListActivity {
 public:
  InteractiveBookIndexActivity(GfxRenderer& renderer, MappedInputManager& input, std::string indexPath);
  static bool isBook(const std::string& path);
  static bool readTitle(const std::string& path, char* buffer, size_t capacity, std::string& title);
  void onEnter() override;

 private:
  static constexpr size_t MAX_CHAPTERS = 16;
  struct Chapter {
    std::string id;
    std::string title;
    std::string source;
    std::string quiz;
  };

  const std::string indexPath;
  const std::string root;
  std::string bookId;
  std::string title;
  std::array<Chapter, MAX_CHAPTERS> chapters;
  std::array<freeink::ui::ListItem, MAX_CHAPTERS> rows{};
  size_t count = 0;

  bool loadIndex();
  int listCount() const override;
  const char* headerTitle() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
};

class InteractiveBookActivity final : public Activity {
 public:
  InteractiveBookActivity(GfxRenderer& renderer, MappedInputManager& input, std::string root, std::string path,
                          std::string chapterKey, bool quizOnly = false);

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  struct Cursor {
    size_t offset = 0;
    size_t row = 0;
  };

  struct Page {
    std::optional<Cursor> next;
    std::optional<size_t> interaction;
  };

  const std::string root;
  const std::string path;
  const std::string chapterKey;
  const bool quizOnly;
  Cursor cursor;
  Page page;
  std::array<Cursor, 16> previousPages{};
  size_t previousCount = 0;
  bool interactionFailed = false;
  std::array<char, 512> line;

  bool layoutPage(Cursor start, bool draw, Page& result);
  bool hasPreviousPage() const;
  bool movePage(bool forward);
  void openInteraction(size_t offset);
  std::unique_ptr<Activity> readInteraction(size_t offset);
};
