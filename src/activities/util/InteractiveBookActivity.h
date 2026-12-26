#pragma once

#include <array>
#include <optional>

#include "activities/Activity.h"

class InteractiveBookActivity final : public Activity {
 public:
  InteractiveBookActivity(GfxRenderer& renderer, MappedInputManager& input, std::string path);
  static bool isBook(const std::string& path);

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

  const std::string path;
  std::string bookId;
  Cursor first;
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
