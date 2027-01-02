#include "StudyLibraryActivity.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <strings.h>

#include <algorithm>
#include <bitset>
#include <cstdio>
#include <ctime>
#include <optional>
#include <string_view>

#include "activities/util/LessonProgress.h"
#include "components/StudyHeatmap.h"
#include "components/UiAppHelpers.h"
#include "components/icons/customListIcons.h"
#include "fontIds.h"

namespace {
constexpr char STUDY_DIR[] = "/Study";
constexpr size_t NAME_BYTES = 512;
constexpr size_t MAX_DIRECTORY_ENTRIES = 256;
constexpr size_t STREAK_WINDOW_DAYS = 4096;
constexpr int ACTIVITY_COLUMNS = 14;
constexpr int ACTIVITY_CELL_GAP = 8;
constexpr int ACTIVITY_MARGIN = 20;
constexpr int ACTIVITY_PADDING = 8;
constexpr int LIST_GAP = 32;
#ifdef OMIT_FONTS
constexpr int ACTIVITY_NUMBER_FONT = NOTOSANS_14_FONT_ID;
#else
constexpr int ACTIVITY_NUMBER_FONT = NOTOSANS_16_FONT_ID;
#endif

int studyDayNumber(const int64_t time) {
  const auto utc = static_cast<time_t>(time);
  tm local{};
  if (!localtime_r(&utc, &local)) return 0;
  const int previousYear = local.tm_year + 1899;
  // A civil day index avoids treating a DST transition as a missed study day.
  return previousYear * 365 + previousYear / 4 - previousYear / 100 + previousYear / 400 + local.tm_yday -
         (local.tm_hour < 4);
}

uint64_t journalKey(const std::string_view path) {
  uint64_t key = 14695981039346656037ULL;
  for (const unsigned char byte : path) key = (key ^ byte) * 1099511628211ULL;
  return key;
}

// A complete tail also ensures the incremental reader starts on a row boundary.
std::optional<uint32_t> journalTail(HalFile& file, const size_t end) {
  if (end == 0) return 0;
  std::array<uint8_t, 32> bytes;
  const size_t length = std::min(end, bytes.size());
  if (!file.seekSet(end - length) || file.read(bytes.data(), length) != static_cast<int>(length) ||
      bytes[length - 1] != '\n') return {};
  uint32_t hash = 2166136261U;
  for (size_t i = 0; i < length; ++i) hash = (hash ^ bytes[i]) * 16777619U;
  return hash;
}
}  // namespace

struct StudyLibraryActivity::ActivityCache {
  struct Journal {
    uint64_t key = 0;
    size_t bytes = 0;
    uint32_t modified = 0;
    uint32_t tail = 0;
  };
  ActivityTotals totals;
  std::array<Journal, MAX_BOOKS> journals;
  lessonProgress::StudyDay day;
  int64_t scannedAt = 0;
  size_t books = 0;
  bool valid = false;
};

struct StudyLibraryActivity::ActivityScan {
  enum class Mode { Full, UpdateCache };
  ActivityTotals totals;
  std::bitset<STREAK_WINDOW_DAYS> days;
  std::optional<lessonProgress::Reader> reader;
  int64_t startedAt = 0;
  lessonProgress::StudyDay day;
  int windowEnd = 0;
  size_t nextBook = 0;
  Mode mode = Mode::Full;
  bool cacheable = true;
};

StudyLibraryActivity::ActivityCache StudyLibraryActivity::activityCache;

StudyLibraryActivity::StudyLibraryActivity(GfxRenderer& renderer, MappedInputManager& input)
    : UiListActivity("StudyLibrary", renderer, input) {}

StudyLibraryActivity::~StudyLibraryActivity() = default;

void StudyLibraryActivity::onEnter() {
  auto loaded = loadBooks();
  {
    RenderLock lock(*this);
    catalog = std::move(loaded);
  }
  UiListActivity::onEnter();
  startActivityScan();
}

void StudyLibraryActivity::loop() {
  advanceActivityScan();
  UiListActivity::loop();
}

void StudyLibraryActivity::startActivityScan() {
  const auto now = lessonProgress::now();
  const int today = now == 0 ? 0 : studyDayNumber(now);
  if (today == 0 || catalog.readFailed || catalog.reachedLimit) {
    finishActivityScan(ActivityStatus::Unavailable);
    return;
  }
  activityScan = makeUniqueNoThrow<ActivityScan>();
  if (!activityScan) {
    finishActivityScan(ActivityStatus::Unavailable);
    return;
  }
  activityScan->startedAt = now;
  activityScan->day = lessonProgress::studyDay(now);
  activityScan->totals.today = today;
  activityScan->windowEnd = today;
  if (activityCache.valid && activityCache.books == catalog.count && activityCache.totals.today == today &&
      activityCache.day.start == activityScan->day.start && activityCache.day.end == activityScan->day.end &&
      activityCache.scannedAt <= now) {
    activityScan->mode = ActivityScan::Mode::UpdateCache;
    activityScan->totals = activityCache.totals;
  } else {
    activityCache.valid = false;
  }
  {
    RenderLock lock(*this);
    if (activityScan->mode == ActivityScan::Mode::UpdateCache) {
      totals = activityScan->totals;
      activityStatus = ActivityStatus::Ready;
    } else {
      activityStatus = ActivityStatus::Loading;
    }
  }
  requestUpdate();
}

void StudyLibraryActivity::restartFullActivityScan() {
  auto& scan = *activityScan;
  activityCache.valid = false;
  scan.reader.reset();
  scan.mode = ActivityScan::Mode::Full;
  scan.totals.ratings.fill(0);
  scan.totals.streak = 0;
  scan.days.reset();
  scan.windowEnd = scan.totals.today;
  scan.nextBook = 0;
  scan.cacheable = true;
  {
    RenderLock lock(*this);
    activityStatus = ActivityStatus::Loading;
  }
  requestUpdate();
}

void StudyLibraryActivity::advanceActivityScan() {
  if (!activityScan) return;
  auto& scan = *activityScan;
  if (scan.reader) {
    size_t budget = 4;
    while (const auto record = scan.reader->next(budget)) {
      if (record->grant || record->limit) continue;
      if (scan.mode == ActivityScan::Mode::UpdateCache) {
        if (!scan.day.contains(record->ratedAt) || record->ratedAt > scan.startedAt || scan.reader->sawReset()) {
          restartFullActivityScan();
          return;
        }
        if (scan.totals.ratings.back()++ == 0) ++scan.totals.streak;
        continue;
      }
      if (record->ratedAt > scan.startedAt) {
        scan.cacheable = false;
        continue;
      }
      const int date = studyDayNumber(record->ratedAt);
      if (date == 0) continue;
      const int offset = scan.windowEnd - date;
      if (offset < 0 || offset >= static_cast<int>(scan.days.size())) continue;
      scan.days.set(static_cast<size_t>(offset));
      if (scan.windowEnd == scan.totals.today && offset < static_cast<int>(ACTIVITY_DAYS)) {
        ++scan.totals.ratings[ACTIVITY_DAYS - 1 - offset];
      }
    }
    if (scan.reader->failed()) {
      finishActivityScan(ActivityStatus::Unavailable);
    } else if (scan.mode == ActivityScan::Mode::UpdateCache && scan.reader->sawReset()) {
      restartFullActivityScan();
    } else if (scan.reader->done()) {
      scan.reader.reset();
    }
    return;
  }

  if (scan.nextBook < catalog.count) {
    const size_t index = scan.nextBook++;
    const auto path = InteractiveBookIndexActivity::progressPathForIndex(catalog.books[index].indexPath);
    if (path.empty()) {
      finishActivityScan(ActivityStatus::Unavailable);
      return;
    }
    auto file = Storage.open(path.c_str());
    if (file ? file.isDirectory() : Storage.exists(path.c_str())) {
      finishActivityScan(ActivityStatus::Unavailable);
      return;
    }
    const uint64_t key = journalKey(path);
    const size_t bytes = file ? file.size() : 0;
    const uint32_t modified = file ? file.modificationTime() : 0;
    auto& journal = activityCache.journals[index];
    size_t startOffset = 0;
    if (scan.mode == ActivityScan::Mode::UpdateCache) {
      if (journal.key == key && journal.bytes == bytes && journal.modified == modified) return;
      if (journal.key != key || bytes <= journal.bytes || journalTail(file, journal.bytes) != journal.tail) {
        restartFullActivityScan();
        return;
      }
      startOffset = journal.bytes;
      activityCache.valid = false;
    }
    if (scan.windowEnd == scan.totals.today) {
      const auto fingerprint = journalTail(file, bytes);
      scan.cacheable &= fingerprint.has_value();
      journal = {key, bytes, modified, fingerprint.value_or(0)};
    }
    if (file) scan.reader.emplace(std::move(file), startOffset);
    return;
  }

  if (scan.mode == ActivityScan::Mode::UpdateCache) {
    finishActivityScan(ActivityStatus::Ready);
    return;
  }
  // A union of study days counts a day once, even when several decks were used.
  size_t offset = scan.windowEnd == scan.totals.today && !scan.days.test(0) ? 1 : 0;
  while (offset < scan.days.size() && scan.days.test(offset)) {
    ++scan.totals.streak;
    ++offset;
  }
  if (offset != scan.days.size()) {
    finishActivityScan(ActivityStatus::Ready);
    return;
  }
  scan.windowEnd -= static_cast<int>(scan.days.size());
  scan.days.reset();
  scan.nextBook = 0;
}

void StudyLibraryActivity::finishActivityScan(const ActivityStatus status) {
  if (status != ActivityStatus::Ready) activityCache.valid = false;
  if (status == ActivityStatus::Ready && activityScan->cacheable) {
    activityCache.totals = activityScan->totals;
    activityCache.day = activityScan->day;
    activityCache.scannedAt = activityScan->startedAt;
    activityCache.books = catalog.count;
    activityCache.valid = true;
  }
  {
    RenderLock lock(*this);
    if (status == ActivityStatus::Ready) totals = activityScan->totals;
    activityStatus = status;
  }
  activityScan.reset();
  requestUpdate();
}

StudyLibraryActivity::Catalog StudyLibraryActivity::loadBooks() {
  Catalog result;
  if (!Storage.ensureDirectoryExists(STUDY_DIR)) {
    result.readFailed = true;
    return result;
  }
  auto dir = Storage.open(STUDY_DIR);
  const auto buffer = makeUniqueNoThrow<char[]>(NAME_BYTES);
  if (!dir || !dir.isDirectory() || !buffer) {
    result.readFailed = true;
    return result;
  }

  size_t examined = 0;
  for (auto entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    if (examined++ == MAX_DIRECTORY_ENTRIES) {
      result.reachedLimit = true;
      break;
    }
    if (!entry.isDirectory() || entry.getName(buffer.get(), NAME_BYTES) == 0 || buffer[0] == '.') continue;
    const std::string folder(buffer.get());
    entry.close();
    Book book;
    book.indexPath = std::string(STUDY_DIR) + "/" + folder + "/index.md";
    if (!InteractiveBookIndexActivity::readTitle(book.indexPath, book.title, book.kind)) {
      continue;
    }
    if (result.count == MAX_BOOKS) {
      result.reachedLimit = true;
      break;
    }
    if (!result.books) {
      result.books = makeUniqueNoThrow<Book[]>(MAX_BOOKS);
      if (!result.books) {
        result.readFailed = true;
        return result;
      }
    }
    if (book.title.isEmpty() && !book.title.concat(folder.c_str(), folder.size())) {
      result.readFailed = true;
      break;
    }
    result.books[result.count++] = std::move(book);
  }

  if (result.count > 1) {
    std::sort(result.books.get(), result.books.get() + result.count, [](const Book& lhs, const Book& rhs) {
      const int order = strcasecmp(lhs.title.c_str(), rhs.title.c_str());
      return order == 0 ? lhs.indexPath < rhs.indexPath : order < 0;
    });
  }
  return result;
}

int StudyLibraryActivity::listCount() const { return static_cast<int>(catalog.count); }

const char* StudyLibraryActivity::headerTitle() const { return tr(STR_STUDY); }

void StudyLibraryActivity::buildScreen(UiScreen& screen) {
  screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
  if (const int height = activityHeight(); height > 0) screen.spacer(static_cast<int16_t>(height + LIST_GAP));
  if (catalog.count == 0) {
    const char* message = tr(STR_STUDY_COPY_BOOKS);
    if (catalog.readFailed) {
      message = tr(STR_STUDY_OPEN_FAILED);
    } else if (catalog.reachedLimit) {
      message = tr(STR_STUDY_BOOK_LIMIT);
    }
    screen.centeredText(message, screen.theme().bodyText);
    return;
  }
  if (catalog.reachedLimit) screen.centeredText(tr(STR_STUDY_BOOK_LIMIT), screen.theme().smallText);
  auto props = makeListProps();
  props.count = static_cast<uint16_t>(catalog.count);
  props.action = ACTION_ROW;
  props.rowProviderCtx = this;
  props.rowProvider = [](void* context, uint16_t index, freeink::ui::ListItem& row) {
    const auto& self = *static_cast<StudyLibraryActivity*>(context);
    const auto& book = self.catalog.books[index];
    row.label = book.title.c_str();
    switch (book.kind) {
      case InteractiveBookIndexActivity::BookKind::Interactive:
        row.icon = listIconFor(UIIcon::Book);
        break;
      case InteractiveBookIndexActivity::BookKind::Flashcards:
        row.icon = freeink::ui::bitmapFromIcon(icon_playing_cards_fan_24);
        break;
      case InteractiveBookIndexActivity::BookKind::Quiz:
        row.icon = listIconFor(UIIcon::Text);
        break;
    }
    row.actionValue = static_cast<int16_t>(index);
  };
  syncListViewport(screen, props);
  screen.list(props);
}

int StudyLibraryActivity::activityCellSize() const {
  const auto insets = safeAreaContentMargin(renderer);
  const int innerWidth = renderer.getScreenWidth() - insets.left - insets.right - 2 * (ACTIVITY_MARGIN + ACTIVITY_PADDING);
  return std::max(0, std::min(24, (innerWidth - (ACTIVITY_COLUMNS - 1) * ACTIVITY_CELL_GAP) / ACTIVITY_COLUMNS));
}

int StudyLibraryActivity::activityHeight() const {
  const auto insets = safeAreaContentMargin(renderer);
  const int line = renderer.getLineHeight(UI_12_FONT_ID);
  const int smallLine = renderer.getLineHeight(UI_10_FONT_ID);
  const int numberLine = std::max(32, renderer.getLineHeight(ACTIVITY_NUMBER_FONT));
  const int cell = activityCellSize();
  const int height = 2 * ACTIVITY_PADDING + line + numberLine + smallLine + 2 * cell + ACTIVITY_CELL_GAP;
  const int available = renderer.getScreenHeight() - insets.top - insets.bottom;
  return cell >= 8 && height + LIST_GAP + 2 * line <= available ? height : 0;
}

void StudyLibraryActivity::drawChrome() {
  UiListActivity::drawChrome();
  const int height = activityHeight();
  if (height == 0) return;
  const auto insets = safeAreaContentMargin(renderer);
  const int x = insets.left + ACTIVITY_MARGIN;
  const int y = insets.top;
  const int width = renderer.getScreenWidth() - insets.right - ACTIVITY_MARGIN - x;
  renderer.drawRoundedRect(x, y, width, height, 1, 14, true);
  const int titleX = x + 2 * ACTIVITY_PADDING;
  const int titleY = y + ACTIVITY_PADDING;
  renderer.drawText(UI_12_FONT_ID, titleX, titleY, tr(STR_STUDY_ALL_DECKS), true, EpdFontFamily::BOLD);
  const int valueY = titleY + renderer.getLineHeight(UI_12_FONT_ID);
  if (activityStatus != ActivityStatus::Ready) {
    const auto message = renderer.truncatedText(
        UI_10_FONT_ID, activityStatus == ActivityStatus::Loading ? tr(STR_LOADING) : tr(STR_STUDY_ACTIVITY_UNAVAILABLE),
        width - 4 * ACTIVITY_PADDING);
    renderer.drawText(UI_10_FONT_ID, titleX, valueY, message.c_str());
    return;
  }

  char streak[48];
  char ratings[48];
  std::snprintf(streak, sizeof(streak), totals.streak == 1 ? tr(STR_STUDY_ONE_DAY_FORMAT) : tr(STR_STUDY_DAYS_FORMAT),
                totals.streak);
  const auto ratingCount = totals.ratings.back();
  std::snprintf(ratings, sizeof(ratings),
                ratingCount == 1 ? tr(STR_STUDY_ONE_RATING_FORMAT) : tr(STR_STUDY_RATING_COUNT_FORMAT), ratingCount);
  const int numberLine = std::max(32, renderer.getLineHeight(ACTIVITY_NUMBER_FONT));
  const auto drawStat = [&](const int left, const char* value, const freeink::Icon& icon) {
    studyHeatmap::drawIcon(renderer, icon, left, valueY + numberLine / 2 - icon.opticalCenterY);
    const int textX = left + icon.w + 6;
    const int available = width / 2 - (textX - left) - 3 * ACTIVITY_PADDING;
    int font = ACTIVITY_NUMBER_FONT;
    if (renderer.getTextWidth(font, value, EpdFontFamily::BOLD) > available) font = UI_12_FONT_ID;
    if (renderer.getTextWidth(font, value, EpdFontFamily::BOLD) > available) font = UI_10_FONT_ID;
    const auto text = renderer.truncatedText(font, value, available, EpdFontFamily::BOLD);
    renderer.drawText(font, textX, valueY + (numberLine - renderer.getLineHeight(font)) / 2, text.c_str(), true,
                      EpdFontFamily::BOLD);
  };
  drawStat(titleX, streak, icon_study_flame_32);
  drawStat(titleX + width / 2 - ACTIVITY_PADDING, ratings, icon_study_check_check_32);

  constexpr StrId weekdays[] = {StrId::STR_STUDY_MON, StrId::STR_STUDY_TUE, StrId::STR_STUDY_WED,
                                StrId::STR_STUDY_THU, StrId::STR_STUDY_FRI, StrId::STR_STUDY_SAT,
                                StrId::STR_STUDY_SUN};
  const int cell = activityCellSize();
  const int pitch = cell + ACTIVITY_CELL_GAP;
  const int gridX = x + (width - (ACTIVITY_COLUMNS * pitch - ACTIVITY_CELL_GAP)) / 2;
  const int weekdayY = valueY + numberLine;
  const int gridY = weekdayY + renderer.getLineHeight(UI_10_FONT_ID);
  const int firstDay = totals.today - static_cast<int>(ACTIVITY_DAYS) + 1;
  for (int column = 0; column < ACTIVITY_COLUMNS; ++column) {
    const int weekday = (firstDay + column) % 7;
    const auto style = weekday == 6 ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const char* label = I18N.get(weekdays[weekday]);
    const int left = gridX + column * pitch;
    const int font = renderer.getTextWidth(UI_10_FONT_ID, label, style) <= pitch - 2 ? UI_10_FONT_ID : SMALL_FONT_ID;
    const int labelWidth = renderer.getTextWidth(font, label, style);
    if (labelWidth <= pitch - 2) {
      const int labelY = weekdayY + (renderer.getLineHeight(UI_10_FONT_ID) - renderer.getLineHeight(font)) / 2;
      renderer.drawText(font, left + (cell - labelWidth) / 2, labelY, label, true, style);
    }
    studyHeatmap::drawCell(renderer, left, gridY, cell, studyHeatmap::level(totals.ratings[column]), false);
    studyHeatmap::drawCell(renderer, left, gridY + pitch, cell,
                           studyHeatmap::level(totals.ratings[ACTIVITY_COLUMNS + column]), column == ACTIVITY_COLUMNS - 1);
  }
}

void StudyLibraryActivity::drawFooter() {
  const auto labels = mappedInput.mapLabels(tr(STR_STUDY_BACK), listCount() ? tr(STR_OPEN) : "", tr(STR_DIR_UP),
                                            tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void StudyLibraryActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  auto book = makeUniqueNoThrow<InteractiveBookIndexActivity>(renderer, mappedInput, catalog.books[index].indexPath);
  if (!book) return;
  activityScan.reset();
  app.clearTapFlash();
  startActivityForResult(std::move(book), [this](const ActivityResult&) { startActivityScan(); });
}

void StudyLibraryActivity::onBackButton() { onGoHome(HomeMenuItem::STUDY); }
