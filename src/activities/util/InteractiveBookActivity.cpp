#include "InteractiveBookActivity.h"

#include <Epub/converters/JpegToFramebufferConverter.h>
#include <FsHelpers.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>

#include <algorithm>

#include "FlashcardActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr std::string_view BOOK_HEADER = "<!-- crosspoint-book version=1 id=";
constexpr unsigned long HOLD_MS = 450;
constexpr int MARGIN = 16;
constexpr int MAX_WRAPPED_ROWS = 128;
constexpr size_t MAX_BOOK_BYTES = 32 * 1024;
constexpr size_t MAX_INTERACTION_BYTES = 1024;
constexpr size_t MAX_INDEX_BYTES = 8 * 1024;

enum class LineStatus { Ok, End, Invalid };

LineStatus readLine(HalFile& file, char* buffer, const size_t capacity, std::string_view& result) {
  const size_t start = file.position();
  const int count = file.read(buffer, capacity);
  if (count <= 0) return count == 0 && start == file.size() ? LineStatus::End : LineStatus::Invalid;

  const std::string_view chunk(buffer, static_cast<size_t>(count));
  size_t length = chunk.find('\n');
  if (length == std::string_view::npos) {
    length = chunk.size();
    if (length >= capacity || start + length != file.size()) return LineStatus::Invalid;
  } else if (length + 1 < chunk.size()) {
    if (!file.seekSet(start + length + 1)) return LineStatus::Invalid;
  }
  if (chunk.substr(0, length).find('\0') != std::string_view::npos) return LineStatus::Invalid;
  if (length > 0 && buffer[length - 1] == '\r') --length;
  buffer[length] = '\0';
  result = {buffer, length};
  return LineStatus::Ok;
}

bool validId(std::string_view id) {
  return !id.empty() && id.size() <= 32 &&
         id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
             std::string_view::npos;
}

std::string_view readBookId(HalFile& file, char* buffer, const size_t capacity) {
  std::string_view text;
  if (readLine(file, buffer, capacity, text) != LineStatus::Ok) return {};
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  if (!text.starts_with(BOOK_HEADER) || !text.ends_with(" -->")) return {};
  const auto id = text.substr(BOOK_HEADER.size(), text.size() - BOOK_HEADER.size() - 4);
  return validId(id) ? id : std::string_view{};
}

std::string_view attribute(std::string_view tag, std::string_view name) {
  size_t cursor = tag.find(' ');
  while (cursor != std::string_view::npos && cursor < tag.size()) {
    while (cursor < tag.size() && tag[cursor] == ' ') ++cursor;
    const auto equals = tag.find("=\"", cursor);
    if (equals == std::string_view::npos) return {};
    const auto end = tag.find('"', equals + 2);
    if (end == std::string_view::npos) return {};
    if (tag.substr(cursor, equals - cursor) == name) return tag.substr(equals + 2, end - equals - 2);
    cursor = end + 1;
  }
  return {};
}

bool isBookRelativePath(std::string_view path) {
  if (path.empty() || path.find_first_of("\\:") != std::string_view::npos) return false;
  while (!path.empty()) {
    const auto slash = path.find('/');
    const auto part = path.substr(0, slash);
    if (part.empty() || part == "." || part == "..") return false;
    if (slash == std::string_view::npos) return true;
    path.remove_prefix(slash + 1);
  }
  return false;
}

bool isMarkdownReference(std::string_view path) {
  return isBookRelativePath(path) && FsHelpers::hasMarkdownExtension(path);
}

std::string_view imageReference(std::string_view text) {
  const auto marker = text.find("](");
  if (!text.starts_with("![") || !text.ends_with(')') || marker == std::string_view::npos) return {};
  const auto image = text.substr(marker + 2, text.size() - marker - 3);
  if (!isBookRelativePath(image) || !FsHelpers::hasJpgExtension(image)) return {};
  return image;
}

std::string plainText(std::string_view text) {
  if (text.starts_with('#')) {
    const auto start = text.find_first_not_of('#');
    if (start != std::string_view::npos && text[start] == ' ') text.remove_prefix(start + 1);
  }
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    if (c != '*') out += c;
  }
  return out;
}

enum class Block { None, Front, Back, Example };

void addText(std::string& output, std::string_view text) {
  if (!output.empty()) output += ' ';
  output += plainText(text);
}

class ChapterMenuActivity final : public UiListActivity {
 public:
  ChapterMenuActivity(GfxRenderer& renderer, MappedInputManager& input, std::string root, std::string title,
                      std::string chapterKey, std::string source, std::string quiz)
      : UiListActivity("InteractiveChapterMenu", renderer, input),
        root(std::move(root)),
        title(std::move(title)),
        chapterKey(std::move(chapterKey)),
        paths{std::move(source), std::move(quiz)} {}

  void onEnter() override {
    {
      RenderLock lock(*this);
      rows[0].label = tr(STR_INTERACTIVE_BOOK_READ_CHAPTER);
      rows[0].actionValue = 0;
      rows[1].label = tr(STR_INTERACTIVE_BOOK_QUIZ);
      rows[1].actionValue = 1;
    }
    UiListActivity::onEnter();
  }

 private:
  const std::string root;
  const std::string title;
  const std::string chapterKey;
  const std::array<std::string, 2> paths;
  std::array<freeink::ui::ListItem, 2> rows{};

  int listCount() const override { return static_cast<int>(rows.size()); }
  const char* headerTitle() const override { return title.c_str(); }

  void buildScreen(UiScreen& screen) override {
    screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
    auto props = makeListProps();
    props.items = rows.data();
    props.count = static_cast<uint16_t>(rows.size());
    props.action = ACTION_ROW;
    syncListViewport(screen, props);
    screen.list(props);
  }

  void activateIndex(const int index) override {
    if (index < 0 || index >= listCount()) return;
    auto child = makeUniqueNoThrow<InteractiveBookActivity>(renderer, mappedInput, root, root + paths[index],
                                                           chapterKey, index == 1);
    if (!child) return;
    app.clearTapFlash();
    startActivityForResult(std::move(child), [](const ActivityResult&) {});
  }
};
}  // namespace

InteractiveBookIndexActivity::InteractiveBookIndexActivity(GfxRenderer& renderer, MappedInputManager& input,
                                                           std::string indexPath)
    : UiListActivity("InteractiveBookIndex", renderer, input),
      indexPath(std::move(indexPath)),
      root(this->indexPath.substr(0, this->indexPath.find_last_of('/') + 1)) {}

bool InteractiveBookIndexActivity::isBook(const std::string& path) {
  if (std::string_view(path).substr(path.find_last_of('/') + 1) != "index.md") return false;
  HalFile file;
  char header[96];
  return Storage.openFileForRead("InteractiveBook", path, file) && !readBookId(file, header, sizeof(header)).empty();
}

bool InteractiveBookIndexActivity::readTitle(const std::string& path, char* buffer, const size_t capacity,
                                             std::string& title) {
  HalFile file = Storage.open(path.c_str());
  if (!file || file.isDirectory() || file.size() > MAX_INDEX_BYTES || readBookId(file, buffer, capacity).empty()) {
    return false;
  }
  title.clear();
  std::string_view text;
  while (readLine(file, buffer, capacity, text) == LineStatus::Ok) {
    if (text.empty()) continue;
    if (text.starts_with("# ") && title.empty()) {
      title = text.substr(2);
      continue;
    }
    return text.starts_with("<cp-chapter ") && text.ends_with("/>");
  }
  return false;
}

bool InteractiveBookIndexActivity::loadIndex() {
  HalFile file;
  if (!Storage.openFileForRead("InteractiveBook", indexPath, file) || file.size() > MAX_INDEX_BYTES) return false;
  const auto buffer = makeUniqueNoThrow<char[]>(512);
  if (!buffer) return false;
  bookId = readBookId(file, buffer.get(), 512);
  if (bookId.empty()) return false;
  std::string_view text;
  for (auto status = readLine(file, buffer.get(), 512, text); status != LineStatus::End;
       status = readLine(file, buffer.get(), 512, text)) {
    if (status != LineStatus::Ok) return false;
    if (text.empty()) continue;
    if (text.starts_with("# ") && title.empty()) {
      title = text.substr(2);
      continue;
    }
    if (!text.starts_with("<cp-chapter ") || !text.ends_with("/>") || count == chapters.size()) return false;
    const auto id = attribute(text, "id");
    const auto label = attribute(text, "title");
    const auto source = attribute(text, "src");
    const auto quiz = attribute(text, "quiz");
    if (!validId(id) || label.empty() || !isMarkdownReference(source) || source == "index.md" ||
        (!quiz.empty() && (!isMarkdownReference(quiz) || quiz == "index.md" || quiz == source))) return false;
    for (size_t i = 0; i < count; ++i) {
      if (chapters[i].id == id) return false;
    }
    auto& chapter = chapters[count];
    chapter.id = id;
    chapter.title = label;
    chapter.source = source;
    chapter.quiz = quiz;
    rows[count].label = chapter.title.c_str();
    rows[count].actionValue = static_cast<int16_t>(count);
    ++count;
  }
  return count > 0;
}

void InteractiveBookIndexActivity::onEnter() {
  {
    RenderLock lock(*this);
    if (!loadIndex()) count = 0;
  }
  UiListActivity::onEnter();
  if (count == 1) activateIndex(0);
}

int InteractiveBookIndexActivity::listCount() const { return static_cast<int>(count); }

const char* InteractiveBookIndexActivity::headerTitle() const {
  return title.empty() ? tr(STR_SELECT_CHAPTER) : title.c_str();
}

void InteractiveBookIndexActivity::buildScreen(UiScreen& screen) {
  screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
  if (count == 0) {
    screen.centeredText(tr(STR_ERROR_GENERAL_FAILURE), screen.theme().bodyText);
    return;
  }
  auto props = makeListProps();
  props.items = rows.data();
  props.count = static_cast<uint16_t>(count);
  props.action = ACTION_ROW;
  syncListViewport(screen, props);
  screen.list(props);
}

void InteractiveBookIndexActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  const auto& chapter = chapters[index];
  const std::string key = bookId + "/" + chapter.id;
  std::unique_ptr<Activity> child;
  if (chapter.quiz.empty()) {
    child = makeUniqueNoThrow<InteractiveBookActivity>(renderer, mappedInput, root, root + chapter.source, key);
  } else {
    child = makeUniqueNoThrow<ChapterMenuActivity>(renderer, mappedInput, root, chapter.title, key, chapter.source,
                                                  chapter.quiz);
  }
  if (!child) return;
  app.clearTapFlash();
  startActivityForResult(std::move(child), [this](const ActivityResult&) {
    if (count == 1) finish();
  });
}

InteractiveBookActivity::InteractiveBookActivity(GfxRenderer& renderer, MappedInputManager& input, std::string root,
                                                 std::string path, std::string chapterKey, const bool quizOnly)
    : Activity("InteractiveBook", renderer, input),
      root(std::move(root)),
      path(std::move(path)),
      chapterKey(std::move(chapterKey)),
      quizOnly(quizOnly) {}

void InteractiveBookActivity::onEnter() {
  Activity::onEnter();
  requestUpdate();
}

void InteractiveBookActivity::loop() {
  using Button = MappedInputManager::Button;
  if (mappedInput.wasLongPressed(Button::Up, HOLD_MS) || mappedInput.wasBackGesture()) {
    finish();
    return;
  }
  std::optional<size_t> interaction;
  {
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock()) return;
    if (!interactionFailed) interaction = page.interaction;
  }
  if (interaction) {
    openInteraction(*interaction);
    return;
  }
  if (mappedInput.wasReleased(Button::Up)) {
    movePage(false);
    return;
  }
  if (mappedInput.wasReleased(Button::Down)) {
    movePage(true);
    return;
  }
  switch (mappedInput.getReleasedFrontButtonPosition()) {
    case 0:
      finish();
      break;
    case 2:
      movePage(false);
      break;
    case 3:
      movePage(true);
      break;
  }
}

bool InteractiveBookActivity::layoutPage(const Cursor start, const bool draw, Page& result) {
  HalFile file;
  if (!Storage.openFileForRead("InteractiveBook", path, file) || !file.seekSet(start.offset)) {
    return false;
  }
  const size_t fileSize = file.size();
  if (fileSize > MAX_BOOK_BYTES) return false;
  const auto area = UITheme::getInstance().getScreenSafeArea(renderer, !BaseTheme::buttonHintsHidden());
  const int x = area.x + MARGIN;
  const int width = area.width - 2 * MARGIN;
  const int top = area.y + MARGIN;
  const int bottom = area.y + area.height - MARGIN;
  const int rowHeight = renderer.getLineHeight(UI_12_FONT_ID);
  if (width <= 0 || rowHeight <= 0 || bottom - top < rowHeight) return false;
  int y = top;
  bool cleared = false;
  const auto clearBeforeDraw = [&] {
    if (!cleared) {
      renderer.clearScreen();
      cleared = true;
    }
  };
  std::string_view text;

  while (file.position() < fileSize) {
    const size_t offset = file.position();
    if (readLine(file, line.data(), line.size(), text) != LineStatus::Ok) return false;
    if (text.empty() || text.starts_with("<cp-section ") || text == "</cp-section>") continue;
    if (text == "<cp-pagebreak />") {
      if (y == top) continue;
      if (file.position() < fileSize) result.next = Cursor{file.position(), 0};
      return true;
    }
    const bool card = text.starts_with("<cp-card ");
    const bool quiz = text.starts_with("<cp-quiz ");
    if (quizOnly && !quiz) return false;
    if (card || quiz) {
      if (y != top) {
        result.next = Cursor{offset, 0};
        return true;
      }
      const auto end = card ? "</cp-card>" : "</cp-quiz>";
      size_t bytes = 0;
      while (true) {
        if (readLine(file, line.data(), line.size(), text) != LineStatus::Ok) return false;
        if (text == end) break;
        bytes += text.size() + 1;
        if (bytes > MAX_INTERACTION_BYTES) return false;
      }
      if (file.position() < fileSize) result.next = Cursor{file.position(), 0};
      result.interaction = offset;
      return true;
    }
    const auto image = imageReference(text);
    if (!image.empty()) {
      const auto imagePath = root + std::string(image);
      JpegToFramebufferConverter decoder;
      ImageDimensions dimensions;
      if (!decoder.getDimensions(imagePath, dimensions) || dimensions.width <= 0 || dimensions.height <= 0) {
        if (y + rowHeight > bottom) {
          result.next = Cursor{offset, 0};
          return true;
        }
        if (draw) {
          clearBeforeDraw();
          renderer.drawText(UI_12_FONT_ID, x, y, tr(STR_FLASHCARD_IMAGE_ERROR));
        }
        y += rowHeight;
        continue;
      }
      const float scale = std::min({1.0f, static_cast<float>(width) / dimensions.width,
                                    static_cast<float>(bottom - top) / dimensions.height});
      const int w = std::max(1, static_cast<int>(scale * dimensions.width));
      const int h = std::max(1, static_cast<int>(scale * dimensions.height));
      if (y + h > bottom) {
        result.next = Cursor{offset, 0};
        return true;
      }
      if (draw) {
        clearBeforeDraw();
        RenderConfig config{x + (width - w) / 2, y, w, h};
        config.useExactDimensions = true;
        if (!decoder.decodeToFramebuffer(imagePath, renderer, config)) {
          renderer.drawText(UI_12_FONT_ID, x, y, tr(STR_FLASHCARD_IMAGE_ERROR));
        }
      }
      y += h;
      continue;
    }
    const auto style = text.starts_with("#") ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const auto content = plainText(text);
    const auto rows = renderer.wrappedText(UI_12_FONT_ID, content.c_str(), width, MAX_WRAPPED_ROWS, style);
    for (size_t row = offset == start.offset ? start.row : 0; row < rows.size(); ++row) {
      if (y + rowHeight > bottom) {
        result.next = Cursor{offset, row};
        return true;
      }
      if (draw) {
        clearBeforeDraw();
        renderer.drawText(UI_12_FONT_ID, x, y, rows[row].c_str(), true, style);
      }
      y += rowHeight;
    }
    y = std::min(bottom, y + 4);
  }
  if (draw) clearBeforeDraw();
  return true;
}

bool InteractiveBookActivity::hasPreviousPage() const {
  return cursor.offset != 0 || cursor.row != 0;
}

bool InteractiveBookActivity::movePage(const bool forward) {
  RenderLock lock(*this);
  if (forward) {
    if (!page.next) return false;
    if (previousCount == previousPages.size()) {
      std::move(previousPages.begin() + 1, previousPages.end(), previousPages.begin());
      --previousCount;
    }
    previousPages[previousCount++] = cursor;
    cursor = *page.next;
  } else if (previousCount > 0) {
    cursor = previousPages[--previousCount];
  } else {
    if (!hasPreviousPage()) return false;
    Cursor previous;
    while (previous.offset < cursor.offset || (previous.offset == cursor.offset && previous.row < cursor.row)) {
      Page candidate;
      if (!layoutPage(previous, false, candidate) || !candidate.next) return false;
      const auto next = *candidate.next;
      if (next.offset == cursor.offset && next.row == cursor.row) {
        cursor = previous;
        break;
      }
      if (next.offset > cursor.offset || (next.offset == cursor.offset && next.row > cursor.row)) return false;
      previous = next;
    }
  }
  page = {};
  interactionFailed = false;
  lock.unlock();
  requestUpdate();
  return true;
}

void InteractiveBookActivity::openInteraction(const size_t offset) {
  // The loop and render share the line buffer.
  RenderLock lock(*this);
  auto child = readInteraction(offset);
  interactionFailed = !child;
  lock.unlock();
  if (child) {
    startActivityForResult(std::move(child), [this](const ActivityResult& result) {
      if (const auto* turn = std::get_if<LessonTurn>(&result.data)) {
        if (!movePage(*turn == LessonTurn::Next)) {
          RenderLock lock(*this);
          interactionFailed = true;
        }
      } else {
        finish();
      }
    });
  } else {
    requestUpdate();
  }
}

std::unique_ptr<Activity> InteractiveBookActivity::readInteraction(const size_t offset) {
  HalFile file;
  std::string_view text;
  if (!Storage.openFileForRead("InteractiveBook", path, file) || !file.seekSet(offset) ||
      readLine(file, line.data(), line.size(), text) != LineStatus::Ok) return {};
  const bool quiz = text.starts_with("<cp-quiz ");
  if (!quiz && !text.starts_with("<cp-card ")) return {};
  const auto id = attribute(text, "id");
  if (!validId(id)) return {};
  const std::string ratingKey = chapterKey + "/" + std::string(id);
  auto card = makeUniqueNoThrow<FlashcardActivity::Card>();
  if (!card) return {};
  if (quiz) {
    const auto answer = attribute(text, "answer");
    if (answer.size() != 1 || answer.front() < 'A' || answer.front() > 'D') return {};
    card->quiz.emplace();
    card->quiz->correct = static_cast<size_t>(answer.front() - 'A');
  } else {
    card->ipa = attribute(text, "ipa");
  }
  const auto end = quiz ? "</cp-quiz>" : "</cp-card>";
  Block block = quiz ? Block::Front : Block::None;
  std::string_view closeTag;
  bool frontSeen = false;
  bool backSeen = false;
  bool exampleSeen = false;
  size_t choiceCount = 0;
  size_t bytes = 0;
  while (true) {
    if (readLine(file, line.data(), line.size(), text) != LineStatus::Ok) return {};
    if (text == end) break;
    bytes += text.size() + 1;
    if (bytes > MAX_INTERACTION_BYTES) return {};
    if (text.empty()) continue;
    if (text == "<cp-front>") {
      if (quiz || block != Block::None || frontSeen) return {};
      frontSeen = true;
      block = Block::Front;
      closeTag = "</cp-front>";
    } else if (text == "<cp-back>") {
      if (quiz || block != Block::None || backSeen) return {};
      backSeen = true;
      block = Block::Back;
      closeTag = "</cp-back>";
    } else if (text == "<cp-explanation>") {
      if (!quiz || block != Block::Front || choiceCount != card->quiz->choices.size()) return {};
      block = Block::Back;
      closeTag = "</cp-explanation>";
    } else if (text == "<cp-example>") {
      if (quiz || block != Block::None || exampleSeen) return {};
      exampleSeen = true;
      block = Block::Example;
      closeTag = "</cp-example>";
    } else if (text == closeTag) {
      block = Block::None;
      closeTag = {};
    } else if (text.starts_with("<cp-") || text.starts_with("</cp-")) {
      return {};
    } else if (quiz && block == Block::Front && text.size() > 5 && text.starts_with("- ") &&
               text[3] == '.' && text[4] == ' ') {
      if (choiceCount >= card->quiz->choices.size() || text[2] != 'A' + static_cast<int>(choiceCount)) return {};
      auto choice = plainText(text.substr(5));
      if (choice.find_first_not_of(" \t") == std::string::npos) return {};
      card->quiz->choices[choiceCount++] = std::move(choice);
    } else if (block == Block::Example) {
      addText(card->example, text);
    } else if (block == Block::Front || block == Block::Back) {
      auto& face = block == Block::Front ? card->front : card->back;
      const auto image = imageReference(text);
      if (image.empty()) {
        if (text.starts_with("![")) return {};
        addText(face.text, text);
      } else {
        if (!face.image.empty()) return {};
        face.image = image;
      }
    } else {
      return {};
    }
  }
  file.close();
  if (!closeTag.empty() || (quiz && choiceCount != card->quiz->choices.size())) return {};
  const bool hasFront = !card->front.text.empty() || !card->front.image.empty();
  const bool hasBack = !card->back.text.empty() || !card->back.image.empty();
  if (!hasFront || (!quiz && !hasBack)) return {};
  return makeUniqueNoThrow<FlashcardActivity>(renderer, mappedInput, root, std::move(card), ratingKey, hasPreviousPage(),
                                              page.next.has_value());
}

void InteractiveBookActivity::render(RenderLock&&) {
  page = {};
  if (!layoutPage(cursor, true, page) || interactionFailed) {
    renderer.clearScreen();
    renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, tr(STR_ERROR_GENERAL_FAILURE));
  } else if (page.interaction) {
    // The input loop opens the card. Skip refreshing the intermediate page.
    return;
  }
  GUI.drawButtonHints(renderer, tr(STR_FLASHCARD_EXIT), "", hasPreviousPage() ? tr(STR_FLASHCARD_PREV_KEY) : "",
                      page.next ? tr(STR_FLASHCARD_NEXT_KEY) : "");
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
