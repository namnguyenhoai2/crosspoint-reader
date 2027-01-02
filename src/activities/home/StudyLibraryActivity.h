#pragma once

#include <WString.h>

#include <array>
#include <memory>

#include "activities/UiListActivity.h"
#include "activities/util/InteractiveBookActivity.h"

class StudyLibraryActivity final : public UiListActivity {
 public:
  StudyLibraryActivity(GfxRenderer& renderer, MappedInputManager& input);
  ~StudyLibraryActivity() override;
  void onEnter() override;
  void loop() override;

 private:
  struct Book {
    String title;
    std::string indexPath;
    InteractiveBookIndexActivity::BookKind kind = InteractiveBookIndexActivity::BookKind::Interactive;
  };
  static constexpr size_t MAX_BOOKS = 64;
  struct Catalog {
    std::unique_ptr<Book[]> books;
    size_t count = 0;
    bool readFailed = false;
    bool reachedLimit = false;
  };
  Catalog catalog;

  static constexpr size_t ACTIVITY_DAYS = 28;
  struct ActivityTotals {
    std::array<unsigned, ACTIVITY_DAYS> ratings{};
    unsigned streak = 0;
    int today = 0;
  };
  enum class ActivityStatus { Loading, Ready, Unavailable };
  struct ActivityCache;
  struct ActivityScan;
  static ActivityCache activityCache;
  std::unique_ptr<ActivityScan> activityScan;
  ActivityTotals totals;
  ActivityStatus activityStatus = ActivityStatus::Loading;

  static Catalog loadBooks();
  void startActivityScan();
  void advanceActivityScan();
  void restartFullActivityScan();
  void finishActivityScan(ActivityStatus status);
  int activityCellSize() const;
  int activityHeight() const;
  int listCount() const override;
  const char* headerTitle() const override;
  void buildScreen(UiScreen& screen) override;
  void drawChrome() override;
  void drawFooter() override;
  void activateIndex(int index) override;
  void onBackButton() override;
};
