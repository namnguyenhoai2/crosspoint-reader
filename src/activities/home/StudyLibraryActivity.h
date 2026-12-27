#pragma once

#include <WString.h>

#include "activities/UiListActivity.h"

class StudyLibraryActivity final : public UiListActivity {
 public:
  StudyLibraryActivity(GfxRenderer& renderer, MappedInputManager& input);
  void onEnter() override;

 private:
  struct Book {
    String title;
    std::string indexPath;
    bool flashcards = false;
  };
  static constexpr size_t MAX_BOOKS = 64;
  struct Catalog {
    std::unique_ptr<Book[]> books;
    size_t count = 0;
    bool readFailed = false;
    bool reachedLimit = false;
  };
  Catalog catalog;

  static Catalog loadBooks();
  int listCount() const override;
  const char* headerTitle() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
};
