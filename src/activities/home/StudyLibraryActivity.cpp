#include "StudyLibraryActivity.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <strings.h>

#include <algorithm>

#include "activities/util/InteractiveBookActivity.h"
#include "components/UiAppHelpers.h"

namespace {
constexpr char STUDY_DIR[] = "/Study";
constexpr size_t NAME_BYTES = 512;
constexpr size_t MAX_DIRECTORY_ENTRIES = 256;
}

StudyLibraryActivity::StudyLibraryActivity(GfxRenderer& renderer, MappedInputManager& input)
    : UiListActivity("StudyLibrary", renderer, input) {}

void StudyLibraryActivity::onEnter() {
  auto loaded = loadBooks();
  {
    RenderLock lock(*this);
    catalog = std::move(loaded);
  }
  UiListActivity::onEnter();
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
    if (!InteractiveBookIndexActivity::readTitle(book.indexPath, book.title, book.flashcards)) {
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
    row.icon = book.flashcards ? freeink::ui::bitmapFromIcon(icon_playing_cards_fan_24) : listIconFor(UIIcon::Book);
    row.actionValue = static_cast<int16_t>(index);
  };
  syncListViewport(screen, props);
  screen.list(props);
}

void StudyLibraryActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  auto book = makeUniqueNoThrow<InteractiveBookIndexActivity>(renderer, mappedInput, catalog.books[index].indexPath);
  if (!book) return;
  app.clearTapFlash();
  startActivityForResult(std::move(book), [](const ActivityResult&) {});
}

void StudyLibraryActivity::onBackButton() { onGoHome(HomeMenuItem::STUDY); }
