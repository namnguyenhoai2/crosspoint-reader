#include "InteractiveBookActivity.h"

#include <Arduino.h>
#include <Epub/converters/JpegToFramebufferConverter.h>
#include <FsHelpers.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <Utf8.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <limits>

#include "CrossPointSettings.h"
#include "FlashcardActivity.h"
#include "LessonProgress.h"
#include "StudyClock.h"
#include "StudyText.h"
#include "activities/reader/ProgressFile.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/IntervalSelectionActivity.h"
#include "components/StudyHeatmap.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/icons/customListIcons.h"
#include "components/icons/listIcons.h"
#include "fontIds.h"

namespace {
constexpr std::string_view BOOK_HEADER = "<!-- crossstudy-book version=1 id=";
constexpr uint32_t READING_POSITION_VERSION = 1;
constexpr unsigned long HOLD_MS = 450;
constexpr int MARGIN = 16;
constexpr int STUDY_OVERVIEW_MARGIN = 20;
constexpr int MAX_CARD_IMAGE_ALT_BYTES = 256;
constexpr int CHAPTER_TEST_ACTION = 1;

enum class TestHold { Ignore, Pending, Move, Open };

TestHold pollTestHold(MappedInputManager& input, const bool available, bool& pending) {
  using Button = MappedInputManager::Button;
  if (available && input.wasPressed(Button::Down)) pending = true;
  if (!pending) return TestHold::Ignore;
  if (input.wasLongPressed(Button::Down, HOLD_MS)) {
    pending = false;
    return TestHold::Open;
  }
  if (input.wasReleased(Button::Down)) {
    pending = false;
    return TestHold::Move;
  }
  pending = input.isPressed(Button::Down);
  return pending ? TestHold::Pending : TestHold::Ignore;
}

int testHintHeight(const GfxRenderer& renderer) {
  return renderer.getLineHeight(UI_10_FONT_ID) + 8;
}

void drawTestHoldHint(GfxRenderer& renderer, const Rect& area) {
  constexpr auto font = UI_10_FONT_ID;
  constexpr int padding = 4;
  constexpr int arrowWidth = 6;
  constexpr int arrowGap = 4;
  const int height = testHintHeight(renderer);
  const int maxLabelWidth = area.width - 2 * MARGIN - 2 * padding - arrowGap - arrowWidth;
  if (maxLabelWidth <= 0 || area.height < height) return;
  const auto label = renderer.truncatedText(font, tr(STR_STUDY_TEST_HOLD), maxLabelWidth, EpdFontFamily::BOLD);
  const int labelWidth = renderer.getTextWidth(font, label.c_str(), EpdFontFamily::BOLD);
  const int width = labelWidth + 2 * padding + arrowGap + arrowWidth;
  const int x = area.x + area.width - MARGIN - width;
  const int y = area.y + area.height - height;
  const int badgeHeight = height - padding;
  renderer.fillRoundedRect(x, y, width, badgeHeight, padding, Color::Black);
  renderer.drawText(font, x + padding, y + padding / 2, label.c_str(), false, EpdFontFamily::BOLD);
  const int arrowX = x + padding + labelWidth + arrowGap;
  const int centerY = y + badgeHeight / 2;
  for (int column = 0; column < arrowWidth; ++column) {
    const int radius = arrowWidth - 1 - column;
    renderer.drawLine(arrowX + column, centerY - radius, arrowX + column, centerY + radius, false);
  }
}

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

LineStatus readLine(HalFile& file, InteractiveMarkdownLine& line, std::string_view& result, const size_t prefix = 0) {
  const size_t begin = file.position();
  const size_t end = file.size();
  if (begin == end) return LineStatus::End;
  if (begin > end) return LineStatus::Invalid;
  size_t used = prefix;
  while (used - prefix < end - begin) {
    if (used >= line.capacity - 1) {
      if (line.capacity > std::numeric_limits<size_t>::max() / 2) return LineStatus::Invalid;
      const size_t capacity = line.capacity * 2;
      auto grown = makeUniqueNoThrow<char[]>(capacity);
      if (!grown) return LineStatus::Invalid;
      std::memcpy(grown.get(), line.data(), used);
      line.overflow = std::move(grown);
      line.capacity = capacity;
    }
    const auto bytes = std::min({end - begin - (used - prefix), line.capacity - 1 - used, size_t{512}});
    char* buffer = line.data();
    if (file.read(buffer + used, bytes) != static_cast<int>(bytes)) return LineStatus::Invalid;
    const std::string_view part(buffer + used, bytes);
    const auto newline = part.find('\n');
    const auto length = newline == std::string_view::npos ? bytes : newline;
    if (part.substr(0, length).find('\0') != std::string_view::npos) return LineStatus::Invalid;
    used += length;
    if (newline != std::string_view::npos) {
      if (newline + 1 < bytes && !file.seekSet(begin + (used - prefix) + 1)) return LineStatus::Invalid;
      break;
    }
  }
  char* buffer = line.data();
  if (used > prefix && buffer[used - 1] == '\r') --used;
  buffer[used] = '\0';
  result = {buffer + prefix, used - prefix};
  return LineStatus::Ok;
}

bool removeStudyComments(HalFile& file, InteractiveMarkdownLine& line, std::string_view& text,
                         const size_t prefix = 0) {
  auto source = text;
  auto open = studyHtmlCommentStart(source, 0);
  if (open == source.npos) return true;
  size_t written = 0;
  while (open != source.npos) {
    if (open != 0) std::memmove(line.data() + prefix + written, source.data(), open);
    written += open;
    source.remove_prefix(open + 4);
    auto close = source.find("-->");
    while (close == text.npos && file.position() < file.size()) {
      if (readLine(file, line, source, prefix + written) != LineStatus::Ok) return false;
      close = source.find("-->");
    }
    source = close == source.npos ? std::string_view{} : source.substr(close + 3);
    open = studyHtmlCommentStart(source, 0);
  }
  auto* buffer = line.data() + prefix;
  if (!source.empty()) std::memmove(buffer + written, source.data(), source.size());
  text = {buffer, written + source.size()};
  if (text.starts_with("<cp-") || text.starts_with("</cp-") || text.starts_with("![")) {
    text = text.substr(0, text.find_last_not_of(" \t") + 1);
  }
  buffer[text.size()] = '\0';
  return true;
}

bool validId(std::string_view id) {
  return !id.empty() && id.size() <= 32 &&
         id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
             std::string_view::npos;
}

std::string_view readBookId(HalFile& file, char* buffer, const size_t capacity,
                            InteractiveBookIndexActivity::BookKind* kind = nullptr) {
  using BookKind = InteractiveBookIndexActivity::BookKind;
  std::string_view text;
  if (readLine(file, buffer, capacity, text) != LineStatus::Ok) return {};
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  if (!text.starts_with(BOOK_HEADER) || !text.ends_with(" -->")) return {};
  const auto header = text.substr(BOOK_HEADER.size(), text.size() - BOOK_HEADER.size() - 4);
  const auto separator = header.find(' ');
  const auto id = header.substr(0, separator);
  if (!validId(id)) return {};
  auto bookKind = BookKind::Interactive;
  if (separator != std::string_view::npos) {
    const auto field = header.substr(separator + 1);
    if (field == "kind=flashcards") bookKind = BookKind::Flashcards;
    else if (field == "kind=quiz") bookKind = BookKind::Quiz;
    else if (field != "kind=interactive") return {};
  }
  if (kind) *kind = bookKind;
  return id;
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

struct StudyImageReference {
  std::string_view path;
  std::string_view alt;
};

StudyImageReference imageReference(std::string_view text) {
  const auto marker = text.find("](");
  if (!text.starts_with("![") || !text.ends_with(')') || marker == std::string_view::npos) return {};
  const auto image = text.substr(marker + 2, text.size() - marker - 3);
  if (!isBookRelativePath(image) || !FsHelpers::hasJpgExtension(image)) return {};
  auto alt = text.substr(2, marker - 2);
  if (alt.find_first_not_of(" \t") == alt.npos) alt = {};
  return {image, alt};
}

size_t studyHeadingLevel(const std::string_view text) {
  const auto level = text.find_first_not_of('#');
  if (level == 0 || level > 6 || level >= text.size()) return 0;
  return text[level] == ' ' || text[level] == '\t' ? level : 0;
}

enum class StudyBlockKind { Text, ListItem, Quote, Rule };

struct StudyBlock {
  StudyBlockKind kind = StudyBlockKind::Text;
  size_t contentOffset = 0;
  size_t markerOffset = 0;
  size_t markerLength = 0;
  size_t depth = 0;
};

StudyBlock studyBlock(const std::string_view text) {
  const auto start = text.find_first_not_of(" \t");
  if (start == text.npos) return {};
  const auto source = text.substr(start);
  const char first = source.front();

  if (first == '>') {
    size_t depth = 0;
    size_t content = start;
    while (content < text.size() && text[content] == '>') {
      ++depth;
      content = text.find_first_not_of(" \t", content + 1);
    }
    return {StudyBlockKind::Quote, std::min(content, text.size()), 0, 0, depth};
  }

  if (first == '-' || first == '*' || first == '_') {
    // Rule markers may be separated by whitespace.
    const auto markers = first == '-' ? "- \t" : first == '*' ? "* \t" : "_ \t";
    if (source.find_first_not_of(markers) == source.npos && std::count(source.begin(), source.end(), first) >= 3) {
      return {StudyBlockKind::Rule};
    }
  }

  size_t markerLength = 0;
  if (first == '-' || first == '+' || first == '*') {
    markerLength = 1;
  } else {
    const auto digits = source.find_first_not_of("0123456789");
    if (digits > 0 && digits <= 9 && (source[digits] == '.' || source[digits] == ')')) markerLength = digits + 1;
  }
  if (markerLength == 0 || markerLength >= source.size()) return {};
  if (source[markerLength] != ' ' && source[markerLength] != '\t') return {};
  const auto content = text.find_first_not_of(" \t", start + markerLength);
  size_t columns = 0;
  for (const char ch : text.substr(0, start)) {
    columns += ch == '\t' ? 4 - columns % 4 : 1;
  }
  return {StudyBlockKind::ListItem, std::min(content, text.size()), start, markerLength, columns / 2};
}

size_t codeIndentPrefix(const std::string_view text) {
  size_t columns = 0;
  for (size_t offset = 0; offset < text.size(); ++offset) {
    if (text[offset] != ' ' && text[offset] != '\t') break;
    columns += text[offset] == '\t' ? 4 - columns % 4 : 1;
    if (columns == 4) return offset + 1;
  }
  return 0;
}

StudyCodeFence readCodeFence(const std::string_view text) {
  const auto indent = text.find_first_not_of(' ');
  if (indent > 3 || indent >= text.size()) return {};
  const char marker = text[indent];
  if (marker != '`' && marker != '~') return {};
  const auto end = std::min(text.size(), text.find_first_not_of(marker, indent));
  if (end - indent < 3) return {};
  return {end - indent, marker, static_cast<uint8_t>(indent)};
}

bool updateCodeFence(const std::string_view text, StudyCodeFence& fence) {
  const auto delimiter = readCodeFence(text);
  if (delimiter.length == 0) return false;
  const auto suffix = text.substr(delimiter.indent + delimiter.length);
  if (fence.length != 0) {
    if (delimiter.marker != fence.marker || delimiter.length < fence.length ||
        suffix.find_first_not_of(" \t") != suffix.npos) {
      return false;
    }
    fence = {};
    return true;
  }
  if (delimiter.marker == '`' && suffix.find('`') != suffix.npos) return false;
  fence = delimiter;
  return true;
}

bool startsStudyBlock(const std::string_view text) {
  return text.find_first_not_of(" \t") == text.npos || text.starts_with("#") || text.starts_with("<cp-") ||
         text.starts_with("</cp-") || text.starts_with("<!--") || text.starts_with("![") || text.starts_with("```") ||
         text.starts_with("~~~") || readCodeFence(text).length != 0 || studyBlock(text).kind != StudyBlockKind::Text;
}

enum class StudyLineBreak { Soft, Spaces, Backslash };

StudyLineBreak studyLineBreak(const std::string_view text) {
  if (text.ends_with("  ")) return StudyLineBreak::Spaces;
  if (text.ends_with('\\')) {
    const auto lastNonSlash = text.find_last_not_of('\\');
    const auto slashCount = text.size() - (lastNonSlash == text.npos ? 0 : lastNonSlash + 1);
    if (slashCount % 2 != 0) return StudyLineBreak::Backslash;
  }
  return StudyLineBreak::Soft;
}

bool readStudyParagraph(HalFile& file, InteractiveMarkdownLine& line, std::string_view& text) {
  const auto lineEnd = [](const std::string_view source) {
    const auto last = source.find_last_not_of(" \t");
    return last == source.npos ? size_t{0} : last + 1;
  };
  auto lineBreak = studyLineBreak(text);
  size_t length = lineEnd(text);
  while (file.position() < file.size()) {
    const size_t nextOffset = file.position();
    // Reserve one byte for the separator and read the next line into the same buffer.
    const size_t prefix = length + 1;
    std::string_view continuation;
    if (readLine(file, line, continuation, prefix) != LineStatus::Ok) return false;
    const bool rawBlock = startsStudyBlock(continuation);
    if (!rawBlock && !removeStudyComments(file, line, continuation, prefix)) return false;
    if (rawBlock || startsStudyBlock(continuation)) {
      if (!file.seekSet(nextOffset)) return false;
      break;
    }
    auto* buffer = line.data();
    const size_t separator = lineBreak == StudyLineBreak::Backslash ? length - 1 : length;
    buffer[separator] = lineBreak == StudyLineBreak::Soft ? ' ' : '\n';
    continuation.remove_prefix(continuation.find_first_not_of(" \t"));
    lineBreak = studyLineBreak(continuation);
    continuation = continuation.substr(0, lineEnd(continuation));
    if (continuation.size() > 0) {
      std::memmove(buffer + separator + 1, continuation.data(), continuation.size());
    }
    length = separator + 1 + continuation.size();
    buffer[length] = '\0';
  }
  text = {line.data(), length};
  return true;
}

enum class Block { None, Front, Back };

std::unique_ptr<Activity> readInteraction(GfxRenderer& renderer, MappedInputManager& input, const std::string& root,
                                          const char* path, const std::string& chapterKey,
                                          InteractiveMarkdownLine& line, size_t offset, bool previous, bool next,
                                          FlashcardActivity::Mode mode,
                                          StudyBrowseProgress* browseProgress,
                                          lessonProgress::Card studyCard = lessonProgress::Card::Review,
                                          lessonProgress::StudyDay day = {},
                                          lessonProgress::DailyUse dailyUse = lessonProgress::DailyUse::None,
                                          FlashcardActivity::Counts counts = {},
                                          FlashcardActivity::TestQuestion* testQuestion = nullptr);

String bookPath(const std::string& root, const String& relative) {
  String path;
  if (!path.concat(root.c_str(), root.size()) || !path.concat(relative)) return {};
  return path;
}

uint32_t reviewKeyHash(const std::string_view prefix, const std::string_view suffix = {}) {
  uint32_t hash = 2166136261U;
  for (const auto byte : prefix) hash = (hash ^ static_cast<uint8_t>(byte)) * 16777619U;
  for (const auto byte : suffix) hash = (hash ^ static_cast<uint8_t>(byte)) * 16777619U;
  return hash;
}

bool addText(String& output, std::string_view text, const bool separate = true) {
  if (text.starts_with('#')) {
    const auto start = text.find_first_not_of('#');
    if (start != std::string_view::npos && text[start] == ' ') text.remove_prefix(start + 1);
  }
  if (separate && !output.isEmpty() && !output.concat(' ')) return false;
  return text.empty() || output.concat(text.data(), text.size());
}

class ChapterMenuActivity final : public UiListActivity {
 public:
  ChapterMenuActivity(GfxRenderer& renderer, MappedInputManager& input, std::string root, const String& title,
                      std::string chapterKey, const String& source, const String& cards, const String& quiz)
      : UiListActivity("InteractiveChapterMenu", renderer, input),
        root(std::move(root)),
        title(title),
        chapterKey(std::move(chapterKey)),
        source(source),
        cards(cards),
        quiz(quiz) {}

  void onEnter() override {
    {
      RenderLock lock(*this);
      int next = 0;
      if (!source.isEmpty()) {
        rows[next].label = tr(STR_INTERACTIVE_BOOK_READ_CHAPTER);
        rows[next].icon = freeink::ui::bitmapFromIcon(icon_book_open_24);
        rows[next].actionValue = next;
        ++next;
      }
      if (!cards.isEmpty()) {
        rows[next].label = tr(STR_INTERACTIVE_BOOK_FLASHCARDS);
        rows[next].icon = freeink::ui::bitmapFromIcon(icon_playing_cards_fan_24);
        rows[next].actionValue = next;
        ++next;
      }
      if (!quiz.isEmpty()) {
        rows[next].label = tr(STR_INTERACTIVE_BOOK_QUIZ);
        rows[next].icon = listIconFor(UIIcon::Text);
        rows[next].actionValue = next;
      }
    }
    UiListActivity::onEnter();
  }

 private:
  const std::string root;
  const String& title;
  const std::string chapterKey;
  const String& source;
  const String& cards;
  const String& quiz;
  std::array<freeink::ui::ListItem, 3> rows{};
  bool testHoldPending = false;

  int listCount() const override { return !source.isEmpty() + !cards.isEmpty() + !quiz.isEmpty(); }
  const char* headerTitle() const override { return title.c_str(); }
  bool quizSelected() { return !quiz.isEmpty() && activeNav().selected == listCount() - 1; }

  bool handleCustomInput() override {
    switch (pollTestHold(mappedInput, quizSelected(), testHoldPending)) {
      case TestHold::Ignore:
        return false;
      case TestHold::Pending:
        return true;
      case TestHold::Move:
        moveSelectionTo(mappedInput.isNavDirectionSwapped()
                            ? ButtonNavigator::previousIndex(activeNav().selected, listCount())
                            : ButtonNavigator::nextIndex(activeNav().selected, listCount()));
        return true;
      case TestHold::Open:
        if (quizSelected()) {
          setResult(ActivityResult{MenuResult{CHAPTER_TEST_ACTION}});
          finish();
        }
        return true;
    }
    return false;
  }

  void drawFooter() override {
    UiListActivity::drawFooter();
    if (quizSelected()) {
      drawTestHoldHint(renderer, UITheme::getInstance().getScreenSafeArea(renderer, !BaseTheme::buttonHintsHidden()));
    }
  }

  void buildScreen(UiScreen& screen) override {
    auto margin = safeAreaContentMargin(renderer);
    if (!quiz.isEmpty()) margin.bottom += testHintHeight(renderer);
    screen.setContentMarginFromScreen(margin);
    auto props = makeListProps();
    props.items = rows.data();
    props.count = static_cast<uint16_t>(listCount());
    props.action = ACTION_ROW;
    syncListViewport(screen, props);
    screen.list(props);
  }

  void activateIndex(const int index) override {
    if (index < 0 || index >= listCount()) return;
    using Content = InteractiveBookActivity::Content;
    const bool hasReading = !source.isEmpty();
    const bool openReading = hasReading && index == 0;
    const bool openCards = !cards.isEmpty() && index == (hasReading ? 1 : 0);
    const auto mode = openReading ? Content::Chapter : (openCards ? Content::Flashcards : Content::Quiz);
    auto path = bookPath(root, openReading ? source : (openCards ? cards : quiz));
    if (path.isEmpty()) return;
    auto child = makeUniqueNoThrow<InteractiveBookActivity>(renderer, mappedInput, root, std::move(path), chapterKey,
                                                           mode);
    if (!child) return;
    app.clearTapFlash();
    startActivityForResult(std::move(child), [](const ActivityResult&) {});
  }
};

using StudyLimitField = lessonProgress::LimitField;

constexpr StrId studyGrantLabel(const StudyLimitField field) {
  return field == StudyLimitField::DeckNew ? StrId::STR_STUDY_ADD_NEW : StrId::STR_STUDY_ADD_REVIEWS;
}

class StudyGrantMenu final : public UiListActivity {
 public:
  StudyGrantMenu(GfxRenderer& renderer, MappedInputManager& input, const bool newCards, const bool reviews)
      : UiListActivity("StudyGrantMenu", renderer, input), count(newCards + reviews) {
    // Restore the shared budget first when both limits are exhausted.
    if (reviews) addRow(0, StudyLimitField::DeckReview);
    if (newCards) addRow(reviews ? 1 : 0, StudyLimitField::DeckNew);
  }

 private:
  const int count;
  std::array<freeink::ui::ListItem, 2> rows{};
  std::array<StudyLimitField, 2> fields{};

  void addRow(const int index, const StudyLimitField field) {
    rows[index].label = I18N.get(studyGrantLabel(field));
    rows[index].actionValue = static_cast<int16_t>(index);
    fields[index] = field;
  }

  int listCount() const override { return count; }
  const char* headerTitle() const override { return tr(STR_STUDY_LEARN_MORE_TODAY); }

  void buildScreen(UiScreen& screen) override {
    screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
    auto props = makeListProps();
    props.items = rows.data();
    props.count = static_cast<uint16_t>(count);
    props.action = ACTION_ROW;
    syncListViewport(screen, props);
    screen.list(props);
  }

  void activateIndex(const int index) override {
    if (index < 0 || index >= count) return;
    app.clearTapFlash();
    setResult(ActivityResult{MenuResult{static_cast<int>(fields[index])}});
    finish();
  }
};

class StudyLimitSettingsActivity final : public UiListActivity {
 public:
  StudyLimitSettingsActivity(GfxRenderer& renderer, MappedInputManager& input, std::string filename,
                             const String& bookTitle, bool* rateQuiz, std::string quizSettingPath)
      : UiListActivity("StudyLimitSettings", renderer, input), filename(std::move(filename)), bookTitle(bookTitle),
        rateQuiz(rateQuiz), quizSettingPath(std::move(quizSettingPath)) {}

  void onEnter() override {
    auto file = Storage.open(filename.c_str());
    bool failed = false;
    if (file && !file.isDirectory()) reader = makeUniqueNoThrow<lessonProgress::Reader>(std::move(file));
    if (!reader) failed = !!file || Storage.exists(filename.c_str());
    RenderLock lock(*this);
    const int length = std::snprintf(title.data(), title.size(), tr(STR_STUDY_THIS_DECK_FORMAT), bookTitle.c_str());
    if (length >= static_cast<int>(title.size())) {
      title[utf8SafeTruncateBuffer(title.data(), static_cast<int>(title.size() - 1))] = '\0';
    }
    loaded = !reader && !failed;
    status = reader ? StrId::STR_LOADING : (failed ? StrId::STR_ERROR_GENERAL_FAILURE : StrId::STR_STUDY_LIMITS);
    lock.unlock();
    UiListActivity::onEnter();
  }

  void loop() override {
    if (reader) {
      size_t budget = 4;
      while (const auto record = reader->next(budget)) {
        if (record->limit) overrides.observe(*record, {});
      }
      if (reader->done()) {
        const bool ok = !reader->failed();
        reader.reset();
        RenderLock lock(*this);
        loaded = ok;
        status = ok ? StrId::STR_STUDY_LIMITS : StrId::STR_ERROR_GENERAL_FAILURE;
        lock.unlock();
        requestUpdate();
      }
    }
    UiListActivity::loop();
  }

 private:
  using Field = lessonProgress::LimitField;
  static constexpr std::array LABELS = {StrId::STR_STUDY_NEW_CARDS_PER_DAY, StrId::STR_STUDY_REVIEWS_PER_DAY};
  static_assert(LABELS.size() == static_cast<size_t>(Field::Count));
  const std::string filename;
  const String& bookTitle;
  bool* const rateQuiz;
  const std::string quizSettingPath;
  std::array<char, 96> title{};
  lessonProgress::LimitOverrides overrides;
  std::unique_ptr<lessonProgress::Reader> reader;
  std::array<std::array<char, 40>, LABELS.size()> values{};
  StrId status = StrId::STR_STUDY_LIMITS;
  bool loaded = false;

  int listCount() const override { return loaded ? static_cast<int>(LABELS.size()) + 1 + (rateQuiz != nullptr) : 0; }
  const char* headerTitle() const override { return status == StrId::STR_STUDY_LIMITS ? title.data() : I18N.get(status); }

  void buildScreen(UiScreen& screen) override {
    screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
    if (!loaded) return;
    auto props = makeListProps();
    props.rowProviderCtx = this;
    props.rowProvider = [](void* context, uint16_t index, freeink::ui::ListItem& item) {
      auto& self = *static_cast<StudyLimitSettingsActivity*>(context);
      item.actionValue = static_cast<int16_t>(index);
      if (index > LABELS.size()) {
        item.label = tr(STR_STUDY_RATE_AFTER_ANSWERING);
        item.value = *self.rateQuiz ? tr(STR_STUDY_RATING_ON) : tr(STR_STUDY_RATING_OFF);
        return;
      }
      if (index == LABELS.size()) {
        item.label = tr(STR_STUDY_RESET_PROGRESS);
        return;
      }
      item.label = I18N.get(LABELS[index]);
      const auto field = static_cast<Field>(index);
      const auto value = self.overrides.get(field);
      auto& text = self.values[index];
      if (value == lessonProgress::INHERIT_LIMIT) {
        std::snprintf(text.data(), text.size(), tr(STR_STUDY_DEFAULT_VALUE_FORMAT),
                      static_cast<unsigned>(defaultLimit(field)));
      } else {
        std::snprintf(text.data(), text.size(), "%u", static_cast<unsigned>(value));
      }
      item.value = text.data();
    };
    props.count = static_cast<uint16_t>(listCount());
    props.action = ACTION_ROW;
    syncListViewport(screen, props);
    screen.list(props);
  }

  static uint16_t defaultLimit(const Field field) {
    const auto& defaults = SETTINGS.studyDailyLimits;
    return field == Field::DeckNew ? defaults.newCards : defaults.reviews;
  }

  void activateIndex(const int index) override {
    if (index < 0 || index >= listCount()) return;
    if (index > static_cast<int>(LABELS.size())) {
      const bool enable = !*rateQuiz;
      HalFile setting;
      const bool saved = enable ? Storage.openFileForWrite("StudyQuiz", quizSettingPath, setting)
                                : Storage.remove(quizSettingPath.c_str());
      if (setting) setting.close();
      RenderLock lock(*this);
      if (saved) *rateQuiz = enable;
      status = saved ? StrId::STR_STUDY_LIMITS : StrId::STR_ERROR_GENERAL_FAILURE;
      lock.unlock();
      requestUpdate();
      return;
    }
    if (index == static_cast<int>(LABELS.size())) {
      auto confirm = makeUniqueNoThrow<ConfirmationActivity>(
          renderer, mappedInput, tr(STR_STUDY_RESET_PROGRESS), tr(STR_STUDY_RESET_PROGRESS_CONFIRM));
      if (!confirm) return;
      app.clearTapFlash();
      startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {
        if (result.isCancelled) return;
        const bool saved = lessonProgress::resetProgress(filename);
        RenderLock lock(*this);
        status = saved ? StrId::STR_STUDY_RESET_PROGRESS_DONE : StrId::STR_ERROR_GENERAL_FAILURE;
        lock.unlock();
        requestUpdate();
      });
      return;
    }
    const auto field = static_cast<Field>(index);
    const auto current = overrides.get(field);
    const uint16_t initialValue = current == lessonProgress::INHERIT_LIMIT ? defaultLimit(field) : current;
    auto picker = makeUniqueNoThrow<IntervalSelectionActivity>(
        renderer, mappedInput, "StudyDeckLimit", LABELS[index], initialValue, -1, StudyDailyLimits::MAX, 1, 20,
        StrId::STR_NONE_OPT, false, StrId::STR_NONE_OPT, StrId::STR_STUDY_INHERIT_LIMIT);
    if (!picker) return;
    app.clearTapFlash();
    startActivityForResult(std::move(picker), [this, field, initialValue](const ActivityResult& result) {
      const auto* selection = std::get_if<IntervalResult>(&result.data);
      if (!selection || selection->value == initialValue) return;
      const auto value = selection->value < 0 ? lessonProgress::INHERIT_LIMIT
                                              : static_cast<uint16_t>(selection->value);
      if (value == overrides.get(field)) return;
      const lessonProgress::LimitChange change{field, value};
      const bool saved = lessonProgress::appendLimit(filename, change);
      RenderLock lock(*this);
      if (saved) overrides.set(change);
      status = saved ? StrId::STR_STUDY_LIMITS : StrId::STR_ERROR_GENERAL_FAILURE;
      lock.unlock();
      requestUpdate();
    });
  }

};
}  // namespace

class InteractiveBookIndexActivity::ReviewActivity final : public Activity {
 public:
  static constexpr int BROWSE_ACTION = 1;
  static constexpr int SETTINGS_ACTION = 2;
  static constexpr int OVERVIEW_ACTION = 3;
  static constexpr int TEST_ACTION = 4;
  ReviewActivity(InteractiveBookIndexActivity& book, const std::optional<size_t> chapterIndex)
      : Activity("FlashcardReview", book.renderer, book.mappedInput), book(book), chapterIndex(chapterIndex) {}

  void onEnter() override {
    Activity::onEnter();
    const auto currentTime = lessonProgress::now();
    const bool ready = prepare(currentTime);
    {
      RenderLock lock(*this);
      sessionOnly = currentTime == 0;
      if (!ready) {
        screen = Screen::Failed;
      } else {
        screen = Screen::Overview;
      }
    }
    requestUpdate();
  }

  void loop() override {
    using Button = MappedInputManager::Button;
    if (canTest() && mappedInput.wasLongPressed(Button::Down, HOLD_MS)) {
      setResult(ActivityResult{MenuResult{TEST_ACTION}});
      finish();
      return;
    }
    if (mappedInput.wasBackGesture() || mappedInput.wasLongPressed(Button::Up, HOLD_MS)) {
      goBack();
      return;
    }
    if (screen != Screen::Cards) {
      if (screen == Screen::Waiting && millis() - checkedAt >= 1000) {
        checkedAt = millis();
        const auto time = lessonProgress::now();
        if (time >= nextLearningAt || (time != 0 && !day.contains(time))) {
          RenderLock lock(*this);
          selectNext(time);
          lock.unlock();
          if (screen != Screen::Cards) requestUpdate();
        } else {
          const auto minutes = minutesUntilWaitingEnds(time);
          if (minutes != waitMinutes) {
            RenderLock lock(*this);
            waitMinutes = minutes;
            lock.unlock();
            requestUpdate();
          }
        }
      }
      if (screen == Screen::Cards) return;
      const int button = releasedOverviewButton();
      if (button == 0) {
        goBack();
      } else if (button == 1 && canBrowse()) {
        setResult(ActivityResult{MenuResult{BROWSE_ACTION}});
        finish();
      } else if (button == 2 && canOpenSettings()) {
        setResult(ActivityResult{MenuResult{SETTINGS_ACTION}});
        finish();
      } else if (button == 3 || mappedInput.wasReleased(Button::Confirm)) {
        if (isUnratedQuiz()) {
          if (canStudyUnratedQuiz()) {
            setResult(ActivityResult{MenuResult{BROWSE_ACTION}});
            finish();
          }
          return;
        }
        const auto time = sessionOnly ? 0 : lessonProgress::now();
        const auto grants = grantOptions(time);
        if (grants.newCards || grants.reviews) {
          openGrantMenu(grants);
          return;
        }
        RenderLock lock(*this);
        switch (screen) {
          case Screen::Overview:
            newAtSessionStart = seenNew;
            reviewsAtSessionStart = seenReview;
            sessionRatings = 0;
            practiced = 0;
            for (size_t i = 0; i < count; ++i) cards[i].skipped = false;
            position = 0;
            selectNext(time);
            break;
          case Screen::Waiting:
          case Screen::Empty:
          case Screen::Complete:
            break;
          case Screen::Cards:
          case Screen::DayChanged:
          case Screen::Failed:
            break;
        }
        lock.unlock();
        if (screen != Screen::Cards) requestUpdate();
      }
      return;
    }
    const auto time = sessionOnly ? 0 : lessonProgress::now();
    if (time != 0 && !day.contains(time)) {
      RenderLock lock(*this);
      screen = Screen::DayChanged;
      lock.unlock();
      requestUpdate();
      return;
    }
    const auto& entry = cards[position];
    const auto& chapter = book.chapters[entry.chapter];
    const auto mode = sessionOnly ? FlashcardActivity::Mode::Practice : FlashcardActivity::Mode::Review;
    const auto path = bookPath(book.root, book.reviewSource(chapter));
    bool hasNext = false;
    for (size_t i = 0; i < count; ++i) {
      if (i != position && available(cards[i], time)) {
        hasNext = true;
        break;
      }
    }
    auto child = path.isEmpty()
                     ? nullptr
                     : readInteraction(renderer, mappedInput, book.root, path.c_str(), book.bookId + "/" + chapter.id,
                                       line, entry.offset, position > 0, hasNext, mode, nullptr, studyCard(entry.state),
                                       day, dailyUse(entry), cardCounts());
    if (!child) {
      RenderLock lock(*this);
      screen = Screen::Failed;
      lock.unlock();
      requestUpdate();
      return;
    }
    startActivityForResult(std::move(child), [this](const ActivityResult& result) {
      const auto* turn = std::get_if<LessonTurn>(&result.data);
      if (const auto* rating = std::get_if<LessonRating>(&result.data)) {
        RenderLock lock(*this);
        auto& card = cards[position++];
        ++sessionRatings;
        ++ratingsByDay.back();
        countDailyUse(dailyUse(card));
        if (rating->stage != LessonStage::Review) {
          card.state = rating->stage == LessonStage::Learning ? State::Learning : State::Relearning;
          card.dueAt = rating->dueAt;
          card.interday = rating->dueAt >= day.end;
          if (nextLearningAt == 0 || card.dueAt < nextLearningAt) nextLearningAt = card.dueAt;
          card.skipped = false;
        } else {
          complete(card);
        }
        selectNext(lessonProgress::now());
        lock.unlock();
        if (screen != Screen::Cards) requestUpdate();
        return;
      }
      if (!turn) {
        returnToOverview();
        return;
      }
      RenderLock lock(*this);
      switch (*turn) {
        case LessonTurn::DayChanged:
          screen = Screen::DayChanged;
          lock.unlock();
          requestUpdate();
          return;
        case LessonTurn::Previous: {
          const auto time = sessionOnly ? 0 : lessonProgress::now();
          for (size_t previous = position; previous > 0;) {
            const auto& candidate = cards[--previous];
            if (candidate.state == State::Done || available(candidate, time)) {
              position = previous;
              break;
            }
          }
          lock.unlock();
          return;
        }
        case LessonTurn::Next:
          cards[position].skipped = true;
          ++position;
          break;
        case LessonTurn::Rated:
          complete(cards[position++]);
          break;
        case LessonTurn::Again:
          if (cards[position].state == State::Done) cards[position].state = State::Due;
          if (position + 1 < count) {
            std::rotate(cards.get() + position, cards.get() + position + 1, cards.get() + count);
          } else {
            position = 0;
          }
          break;
      }
      selectNext(sessionOnly ? 0 : lessonProgress::now());
      lock.unlock();
      if (screen != Screen::Cards) requestUpdate();
    });
  }

  void render(RenderLock&&) override {
    const char* message = "";
    const auto time = sessionOnly ? 0 : lessonProgress::now();
    const auto grants = isUnratedQuiz() ? GrantOptions{} : grantOptions(time);
    const bool canGrant = grants.newCards || grants.reviews;
    const char* continueHint = canGrant ? tr(STR_STUDY_LEARN_MORE) : "";
    switch (screen) {
      case Screen::Cards:
        return;
      case Screen::Overview:
        if (isUnratedQuiz()) {
          if (canStudyUnratedQuiz()) continueHint = tr(STR_STUDY_LEARN);
        } else if (sessionOnly && count != 0) {
          continueHint = tr(STR_STUDY_PRACTICE);
        } else if (!canGrant && (grants.ready || learningToday != 0)) {
          continueHint = tr(STR_STUDY_LEARN);
        }
        break;
      case Screen::Empty:
        if (grants.needsBoth) {
          message = tr(STR_STUDY_GRANT_BOTH);
        } else if (reviewLimitReached()) {
          message = tr(STR_STUDY_REVIEW_LIMIT_REACHED);
        } else {
          message = grants.newCards ? tr(STR_STUDY_NEW_LIMIT_REACHED) : tr(STR_STUDY_LEARN_EMPTY);
        }
        break;
      case Screen::Waiting:
        message = tr(STR_STUDY_WAIT_LEARNING);
        break;
      case Screen::Complete:
        break;
      case Screen::Failed:
        message = tr(STR_ERROR_GENERAL_FAILURE);
        break;
      case Screen::DayChanged:
        message = tr(STR_STUDY_DAY_CHANGED);
        break;
    }
    renderer.clearScreen();
    if (screen == Screen::Overview) {
      drawStudyOverview(grants, time);
    } else if (screen == Screen::Waiting) {
      char detail[80];
      const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
      renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, message);
      std::snprintf(detail, sizeof(detail), tr(STR_STUDY_QUEUE_LEARNING_FORMAT), waitingCards);
      renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN + lineHeight, detail);
      if (waitMinutes != 0) {
        const char* format = nextLearningAt >= day.end ? tr(STR_STUDY_REOPEN_MINUTES_FORMAT)
                                                       : tr(STR_STUDY_NEXT_CARD_MINUTES_FORMAT);
        std::snprintf(detail, sizeof(detail), format, waitMinutes);
        renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN + 2 * lineHeight, detail);
      } else {
        renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN + 2 * lineHeight, tr(STR_STUDY_WAIT_CHECK_CLOCK));
      }
      if (SETTINGS.showCardCounts) {
        const auto counts = cardCounts();
        std::snprintf(detail, sizeof(detail), "%u + %u + %u", counts.fresh, counts.learning, counts.review);
        renderer.drawText(UI_10_FONT_ID, MARGIN, MARGIN + 3 * lineHeight, detail);
      }
    } else if (screen == Screen::Complete) {
      drawSessionSummary(grants);
    } else {
      renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, message);
    }
    const char* browseHint = canBrowse() ? tr(STR_STUDY_BROWSE_DECK) : "";
    const char* settingsHint = canOpenSettings() ? (book.quizDeck ? tr(STR_SETTINGS_TITLE) : tr(STR_STUDY_LIMITS)) : "";
    drawOverviewButtons(tr(STR_STUDY_BACK), browseHint, settingsHint, continueHint);
    if (canTest()) drawTestHoldHint(renderer, overviewArea());
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  }

 private:
  enum class Screen : uint8_t { Cards, Overview, Waiting, Empty, Complete, DayChanged, Failed };

  Rect overviewArea() const {
    auto area = UITheme::getInstance().getScreenSafeArea(renderer, !BaseTheme::buttonHintsHidden());
#if FREEINK_CAP_TOUCH
    if (mappedInput.hasTouch()) area.height -= TOUCH_BUTTON_HEIGHT;
#endif
    return area;
  }

#if FREEINK_CAP_TOUCH
  static constexpr int TOUCH_BUTTON_HEIGHT = 44;
#endif

  int releasedOverviewButton() const {
#if FREEINK_CAP_TOUCH
    if (mappedInput.hasTouch()) {
      const auto area = overviewArea();
      const int top = area.y + area.height;
      int column = -1;
      if (mappedInput.colTouch(column, area.x, area.width / 4, 4, top, top + TOUCH_BUTTON_HEIGHT) ==
          MappedInputManager::RowTouch::Tap) {
        return column;
      }
    }
#endif
    return mappedInput.getReleasedFrontButtonPosition();
  }

  void drawOverviewButtons(const char* back, const char* browse, const char* settings, const char* study) const {
#if FREEINK_CAP_TOUCH
    if (mappedInput.hasTouch()) {
      const auto area = overviewArea();
      const int top = area.y + area.height;
      const int width = area.width / 4;
      const int font = UI_10_FONT_ID;
      const int y = top + (TOUCH_BUTTON_HEIGHT - renderer.getLineHeight(font)) / 2;
      const std::array labels{back, browse, settings, study};
      for (size_t i = 0; i < labels.size(); ++i) {
        if (!*labels[i]) continue;
        const int x = area.x + static_cast<int>(i) * width;
        const auto label = renderer.truncatedText(font, labels[i], width - 8);
        renderer.drawRect(x + 1, top + 1, width - 2, TOUCH_BUTTON_HEIGHT - 2);
        renderer.drawText(font, x + (width - renderer.getTextWidth(font, label.c_str())) / 2, y, label.c_str());
      }
      return;
    }
#endif
    GUI.drawButtonHints(renderer, back, browse, settings, study);
  }

  void returnToOverview() {
    setResult(ActivityResult{MenuResult{OVERVIEW_ACTION}});
    finish();
  }

  void goBack() {
    switch (screen) {
      case Screen::Cards:
      case Screen::Waiting:
      case Screen::Empty:
      case Screen::Complete:
      case Screen::DayChanged:
        returnToOverview();
        return;
      case Screen::Overview:
      case Screen::Failed:
        finish();
        return;
    }
  }

  enum class State : uint8_t { Learning, Relearning, Due, New, Future, Done };
  struct Entry {
    int64_t dueAt = 0;
    uint32_t hash;
    size_t offset;
    uint16_t chapter;
    State state;
    uint8_t rating = 0;
    // Practice counts each card once even if Prev returns to it.
    bool counted = false;
    bool interday = false;
    bool skipped = false;
  };

  const InteractiveBookIndexActivity& book;
  const std::optional<size_t> chapterIndex;
  std::unique_ptr<Entry[]> cards;
  size_t count = 0;
  size_t scannedCount = 0;
  size_t position = 0;
  unsigned newAtSessionStart = 0;
  unsigned reviewsAtSessionStart = 0;
  unsigned sessionRatings = 0;
  unsigned practiced = 0;
  unsigned seenNew = 0;
  unsigned seenReview = 0;
  unsigned newLimit = SETTINGS.studyDailyLimits.newCards;
  unsigned reviewLimit = SETTINGS.studyDailyLimits.reviews;
  unsigned newBudget = 0;
  unsigned newToday = 0;
  unsigned learningToday = 0;
  unsigned dueToday = 0;
  size_t deckSize = 0;
  static constexpr size_t HISTORY_WEEKS = 6;
  static constexpr size_t DAYS_PER_WEEK = 7;
  static constexpr size_t HISTORY_DAYS = HISTORY_WEEKS * DAYS_PER_WEEK;
  std::array<unsigned, HISTORY_DAYS> ratingsByDay{};
  unsigned streakBeforeToday = 0;
  lessonProgress::StudyDay day;
  int64_t nextLearningAt = 0;
  unsigned waitingCards = 0;
  unsigned waitMinutes = 0;
  unsigned long checkedAt = 0;
  Screen screen = Screen::Cards;
  bool sessionOnly = false;
  InteractiveMarkdownLine line;

  bool includesChapter(const size_t index) const { return !chapterIndex || *chapterIndex == index; }

  const char* reviewTitle() const {
    return chapterIndex ? book.chapters[*chapterIndex].title.c_str() : book.title.c_str();
  }

  static lessonProgress::Card studyCard(const State state) {
    switch (state) {
      case State::New: return lessonProgress::Card::New;
      case State::Learning: return lessonProgress::Card::Learning;
      case State::Relearning: return lessonProgress::Card::Relearning;
      case State::Due:
      case State::Future:
      case State::Done: return lessonProgress::Card::Review;
    }
    return lessonProgress::Card::Review;
  }

  bool available(const Entry& card, const int64_t time) const {
    switch (card.state) {
      case State::New: return sessionOnly || (seenNew < newLimit && seenNew < newBudget);
      case State::Learning:
      case State::Relearning: return card.dueAt <= time && (!card.interday || remainingReviews() != 0);
      case State::Due: return remainingReviews() != 0;
      case State::Future:
      case State::Done: return false;
    }
    return false;
  }

  unsigned minutesUntilWaitingEnds(const int64_t time) const {
    const auto end = std::min(nextLearningAt, day.end);
    if (time == 0 || time >= end) return 0;
    return static_cast<unsigned>((end - time - 1) / 60 + 1);
  }

  unsigned remainingReviews() const {
    return reviewLimit - std::min(reviewLimit, seenNew + seenReview);
  }

  bool reviewLimitReached() const {
    if (sessionOnly || remainingReviews() != 0) return false;
    for (size_t i = 0; i < count; ++i) {
      const auto& card = cards[i];
      if (card.state == State::New ||
          (dailyUse(card) == lessonProgress::DailyUse::Review && card.dueAt < day.end)) return true;
    }
    return false;
  }

  static lessonProgress::DailyUse dailyUse(const Entry& card) {
    if (card.state == State::New) return lessonProgress::DailyUse::New;
    if (card.state == State::Due || ((card.state == State::Learning || card.state == State::Relearning) && card.interday)) {
      return lessonProgress::DailyUse::Review;
    }
    return lessonProgress::DailyUse::None;
  }

  FlashcardActivity::Counts cardCounts() const {
    FlashcardActivity::Counts result;
    if (!SETTINGS.showCardCounts) return result;
    for (size_t i = 0; i < count; ++i) {
      const auto& card = cards[i];
      if (card.state == State::Done || card.state == State::Future) continue;
      if (!sessionOnly && card.dueAt >= day.end) continue;
      switch (dailyUse(card)) {
        case lessonProgress::DailyUse::New:
          ++result.fresh;
          break;
        case lessonProgress::DailyUse::Review:
          ++result.review;
          break;
        case lessonProgress::DailyUse::None:
          ++result.learning;
          break;
      }
    }
    if (!sessionOnly) {
      const unsigned ceiling = std::min(newLimit, newBudget);
      result.fresh = std::min(result.fresh, ceiling - std::min(ceiling, seenNew));
      result.review = std::min(result.review, remainingReviews());
    }
    if (position < count && cards[position].state != State::Done) result.active = dailyUse(cards[position]);
    return result;
  }

  void countDailyUse(const lessonProgress::DailyUse use) {
    if (use == lessonProgress::DailyUse::New) ++seenNew;
    if (use == lessonProgress::DailyUse::Review) ++seenReview;
  }

  struct GrantOptions {
    bool ready = false;
    bool newCards = false;
    bool reviews = false;
    bool needsBoth = false;
  };

  GrantOptions grantOptions(const int64_t time) const {
    if (sessionOnly || !day.contains(time)) return {};
    if (screen != Screen::Overview && screen != Screen::Empty && screen != Screen::Complete &&
        screen != Screen::Waiting) return {};

    bool pendingNew = false;
    bool pendingReview = false;
    for (size_t i = 0; i < count; ++i) {
      const auto& card = cards[i];
      if (available(card, time)) return {.ready = true};
      pendingNew |= card.state == State::New;
      pendingReview |= dailyUse(card) == lessonProgress::DailyUse::Review && card.dueAt <= time;
    }

    const bool sharedFull = remainingReviews() == 0;
    const bool canRaiseShared = reviewLimit < StudyDailyLimits::MAX && seenNew + seenReview < StudyDailyLimits::MAX;
    const bool canRaiseNew = newLimit < StudyDailyLimits::MAX && seenNew < StudyDailyLimits::MAX;
    const bool newFull = seenNew >= newLimit;
    const bool raiseNew = pendingNew && newFull && canRaiseNew && (!sharedFull || canRaiseShared);
    const bool raiseReviews = sharedFull && canRaiseShared && (pendingReview || (pendingNew && (!newFull || raiseNew)));
    return {.newCards = raiseNew, .reviews = raiseReviews, .needsBoth = raiseNew && raiseReviews && !pendingReview};
  }

  void openGrantMenu(const GrantOptions& options) {
    auto menu = makeUniqueNoThrow<StudyGrantMenu>(renderer, mappedInput, options.newCards, options.reviews);
    if (!menu) return;
    startActivityForResult(std::move(menu), [this](const ActivityResult& result) {
      const auto* choice = std::get_if<MenuResult>(&result.data);
      if (!choice) return;
      const auto field = static_cast<StudyLimitField>(choice->action);
      const bool newCards = field == StudyLimitField::DeckNew;
      const int maximum = StudyDailyLimits::MAX - (newCards ? newLimit : reviewLimit);
      auto picker = makeUniqueNoThrow<IntervalSelectionActivity>(
          renderer, mappedInput, "StudyGrantAmount", studyGrantLabel(field), std::min(newCards ? 5 : 10, maximum),
          1, maximum, 1, 1, StrId::STR_STUDY_GRANT_AMOUNT_FORMAT);
      if (!picker) return;
      startActivityForResult(std::move(picker), [this, field](const ActivityResult& result) {
        const auto* selection = std::get_if<IntervalResult>(&result.data);
        if (!selection) return;
        applyGrant({field, static_cast<uint16_t>(selection->value)});
      });
    });
  }

  void applyGrant(const lessonProgress::LimitChange grant) {
    const auto time = lessonProgress::now();
    const bool today = day.contains(time);
    const bool saved = today && lessonProgress::appendGrant(book.progressPath(), time, grant);
    RenderLock lock(*this);
    if (!today) {
      screen = Screen::DayChanged;
    } else if (!saved) {
      screen = Screen::Failed;
    } else {
      auto& limit = grant.field == StudyLimitField::DeckNew ? newLimit : reviewLimit;
      limit += grant.value;
      updateOverviewCounts(time);
      screen = Screen::Overview;
    }
    lock.unlock();
    requestUpdate();
  }

  bool canBrowse() const {
    return (book.quizDeck || chapterIndex || book.count == 1) && (screen == Screen::Overview || screen == Screen::Failed);
  }

  bool isUnratedQuiz() const { return book.quizDeck && !book.rateQuiz; }
  bool canTest() const { return book.quizDeck && screen == Screen::Overview && deckSize != 0; }

  bool canStudyUnratedQuiz() const { return screen == Screen::Overview && deckSize != 0; }

  bool canOpenSettings() const {
    return (book.quizDeck || book.count == 1) && screen == Screen::Overview;
  }

  void complete(Entry& card) {
    card.skipped = false;
    if (sessionOnly && !card.counted) {
      ++practiced;
      card.counted = true;
    }
    card.state = State::Done;
  }

  void selectNext(const int64_t time) {
    if (time != 0 && !day.contains(time)) {
      screen = Screen::DayChanged;
      return;
    }
    if (nextLearningAt != 0 && nextLearningAt <= time) {
      nextLearningAt = 0;
      size_t firstDue = count;
      for (size_t i = 0; i < count; ++i) {
        const auto& card = cards[i];
        if (card.skipped || (card.state != State::Learning && card.state != State::Relearning) ||
            (card.interday && remainingReviews() == 0)) continue;
        if (available(card, time)) {
          if (firstDue == count || card.dueAt < cards[firstDue].dueAt) firstDue = i;
        } else if (nextLearningAt == 0 || card.dueAt < nextLearningAt) {
          nextLearningAt = card.dueAt;
        }
      }
      if (firstDue != count) {
        nextLearningAt = cards[firstDue].dueAt;
        position = firstDue;
        screen = Screen::Cards;
        return;
      }
    }
    while (position < count && (cards[position].skipped || !available(cards[position], time))) ++position;
    if (position < count) {
      screen = Screen::Cards;
      return;
    }
    nextLearningAt = 0;
    waitingCards = 0;
    size_t firstSkipped = count;
    for (size_t i = 0; i < count; ++i) {
      const auto& card = cards[i];
      if (card.skipped && available(card, time)) {
        if (firstSkipped == count) firstSkipped = i;
        continue;
      }
      if (card.state == State::Learning || card.state == State::Relearning) {
        if (card.interday && remainingReviews() == 0) continue;
        if (available(card, time)) {
          position = i;
          screen = Screen::Cards;
          return;
        }
        ++waitingCards;
        if (nextLearningAt == 0 || card.dueAt < nextLearningAt) nextLearningAt = card.dueAt;
      } else if (available(card, time)) {
        position = i;
        screen = Screen::Cards;
        return;
      }
    }
    if (firstSkipped != count) {
      for (size_t i = 0; i < count; ++i) cards[i].skipped = false;
      position = firstSkipped;
      screen = Screen::Cards;
    } else if (nextLearningAt != 0) {
      screen = Screen::Waiting;
      waitMinutes = minutesUntilWaitingEnds(time);
    } else {
      screen = sessionRatings == 0 && practiced == 0 ? Screen::Empty : Screen::Complete;
    }
  }

  // Count first so the exact-sized queue is the only allocation for deck entries.
  bool scanCards(Entry* output, const size_t capacity, size_t& found, const std::optional<size_t> practiceChapter) {
    found = 0;
    const size_t firstChapter = practiceChapter.value_or(0);
    const size_t chapterEnd = practiceChapter ? firstChapter + 1 : book.count;
    for (size_t chapter = firstChapter; chapter < chapterEnd; ++chapter) {
      const auto& source = book.chapters[chapter];
      const auto prefix = book.bookId + "/" + source.id + "/";
      HalFile file;
      const auto path = bookPath(book.root, book.reviewSource(source));
      if (path.isEmpty() || !Storage.openFileForRead("FlashcardReview", path.c_str(), file)) return false;
      std::string_view text;
      std::string_view closeTag;
      StudyCodeFence fence;
      while (file.position() < file.size()) {
        const auto offset = file.position();
        if (readLine(file, line, text) != LineStatus::Ok) return false;
        if (closeTag.empty() && (updateCodeFence(text, fence) || fence.length != 0)) continue;
        if (closeTag.empty() && codeIndentPrefix(text) != 0) continue;
        if (!removeStudyComments(file, line, text)) return false;
        if (!closeTag.empty()) {
          if (text == closeTag) closeTag = {};
          continue;
        }
        const bool quiz = text.starts_with("<cp-quiz ");
        if (!quiz && !text.starts_with("<cp-card ")) continue;
        closeTag = quiz ? "</cp-quiz>" : "</cp-card>";
        if (quiz != book.quizDeck) continue;
        const auto id = attribute(text, "id");
        if (!validId(id)) return false;
        if (output) {
          if (found == capacity) return false;
          output[found] = {0, reviewKeyHash(prefix, id), offset, static_cast<uint16_t>(chapter), State::New};
        }
        ++found;
      }
      if (!closeTag.empty()) return false;
    }
    return true;
  }

  void drawSessionSummary(const GrantOptions& grants) const {
    const auto area = overviewArea();
    constexpr int font = UI_12_FONT_ID;
#ifdef OMIT_FONTS
    constexpr int numberFont = NOTOSANS_14_FONT_ID;
#else
    constexpr int numberFont = NOTOSANS_18_FONT_ID;
#endif
    constexpr int stackOffset = 4;
    constexpr int radius = 18;
    const int lineHeight = renderer.getLineHeight(font);
    const int numberLine = renderer.getLineHeight(numberFont);
    const int ascent = renderer.getTextHeight(font);
    const int numberAscent = renderer.getTextHeight(numberFont);
    const int bottom = area.y + area.height;
    const int gap = area.height < 540 ? 4 : 8;
    const bool x3Layout = renderer.getOrientation() == GfxRenderer::Orientation::Portrait &&
                          renderer.getScreenWidth() == 528 && renderer.getScreenHeight() == 792 &&
                          area.x <= 20 && area.x + area.width >= 508 && area.y <= 12 && bottom >= 744 &&
                          lineHeight <= 30 && numberLine <= 51;
    const int x = x3Layout ? 20 : area.x + STUDY_OVERVIEW_MARGIN;
    const int width = x3Layout ? 488 : area.width - 2 * STUDY_OVERVIEW_MARGIN;
    if (width <= 0 || lineHeight <= 0 || numberLine <= 0) return;

    const auto drawCentered = [&](const int id, const char* text, const int center, const int y, const int maxWidth,
                                  const EpdFontFamily::Style style) {
      const auto fit = renderer.truncatedText(id, text, maxWidth, style);
      renderer.drawText(id, center - renderer.getTextWidth(id, fit.c_str(), style) / 2, y, fit.c_str(), true, style);
    };
    const auto title = renderer.truncatedText(numberFont, reviewTitle(), width, EpdFontFamily::BOLD);
    const int top = area.y + MARGIN;
    renderer.drawText(numberFont, x, x3Layout ? 54 - numberAscent : top, title.c_str(), true, EpdFontFamily::BOLD);
    renderer.drawText(font, x, x3Layout ? 88 - ascent : top + numberLine, tr(STR_STUDY_SESSION_SUMMARY));
    const int headerRule = x3Layout ? 101 : top + numberLine + lineHeight + gap;
    renderer.drawLine(x, headerRule, x + width - 1, headerRule);

    const int statusY = x3Layout ? 738 - ascent : bottom - lineHeight - gap;
    const int statusRule = x3Layout ? 706 : statusY - gap;
    const int boxHeight = x3Layout ? 139 : numberLine + lineHeight + 3 * gap;
    const int limitsHeight = 3 * lineHeight + 2 * gap;
    const int heroTop = headerRule + 2 * gap;
    const int heroTextHeight = numberLine + lineHeight;
    const int reserved = sessionOnly ? lineHeight : boxHeight + 2 * stackOffset + limitsHeight;
    const int iconSize = std::min(72, statusRule - heroTop - heroTextHeight - reserved - 6 * gap);
    const int center = x + width / 2;
    int headlineY = heroTop;
    if (iconSize >= 24) {
      const int iconTop = x3Layout ? 140 : heroTop;
      const int iconLeft = center - iconSize / 2;
      renderer.drawRoundedRect(iconLeft, iconTop, iconSize, iconSize, 2, iconSize / 2, true);
      renderer.drawLine(center - iconSize / 5, iconTop + iconSize / 2, center - iconSize / 20,
                        iconTop + iconSize * 2 / 3, 4, true);
      renderer.drawLine(center - iconSize / 20, iconTop + iconSize * 2 / 3, center + iconSize / 4,
                        iconTop + iconSize / 3, 4, true);
      headlineY = iconTop + iconSize + gap;
    }
    if (x3Layout) headlineY = 259 - numberAscent;
    drawCentered(numberFont, tr(STR_STUDY_SESSION_COMPLETE), center, headlineY, width, EpdFontFamily::BOLD);
    char label[80];
    if (sessionOnly) {
      std::snprintf(label, sizeof(label), tr(STR_STUDY_LEARN_PRACTICED_FORMAT), practiced);
      drawCentered(font, label, center, headlineY + numberLine + gap, width, EpdFontFamily::REGULAR);
      return;
    }
    drawCentered(font, tr(STR_STUDY_SESSION_PRAISE), center, x3Layout ? 295 - ascent : headlineY + numberLine, width,
                 EpdFontFamily::REGULAR);

    const int boxY = x3Layout ? 341 : headlineY + heroTextHeight + 2 * gap;
    const int boxWidth = width - 2 * stackOffset;
    if (boxWidth < 3 * lineHeight || boxY + boxHeight + 2 * stackOffset > statusRule) return;
    for (int layer = 2; layer >= 0; --layer) {
      const int offset = layer * stackOffset;
      renderer.fillRoundedRect(x + offset, boxY + offset, boxWidth, boxHeight, radius, Color::White);
      renderer.drawRoundedRect(x + offset, boxY + offset, boxWidth, boxHeight, 2, radius, true);
    }
    const unsigned values[] = {seenNew - newAtSessionStart, seenReview - reviewsAtSessionStart, sessionRatings};
    const StrId names[] = {StrId::STR_STUDY_NEW_CARDS_LABEL, StrId::STR_STUDY_SESSION_REVIEWS,
                           StrId::STR_STUDY_SESSION_RATINGS};
    const int column = boxWidth / 3;
    const int countY = x3Layout ? 404 - numberAscent : boxY + gap;
    const int nameY = x3Layout ? 443 - ascent : countY + numberLine;
    for (int i = 0; i < 3; ++i) {
      const int columnCenter = x + i * column + column / 2;
      std::snprintf(label, sizeof(label), "%u", values[i]);
      drawCentered(numberFont, label, columnCenter, countY, column - gap, EpdFontFamily::BOLD);
      drawCentered(font, I18N.get(names[i]), columnCenter, nameY, column - gap, EpdFontFamily::REGULAR);
    }

    const int limitsY = x3Layout ? 544 - ascent : boxY + boxHeight + 2 * stackOffset + gap;
    const int limitRule = x3Layout ? 560 : limitsY + lineHeight + gap / 2;
    if (limitRule + 2 * lineHeight + gap < statusRule) {
      renderer.drawText(font, x, limitsY, tr(STR_STUDY_DAILY_LIMITS_USED), true, EpdFontFamily::BOLD);
      renderer.drawLine(x, limitRule, x + width - 1, limitRule);
      const auto drawLimit = [&](const char* name, const unsigned used, const unsigned limit, const int y) {
        std::snprintf(label, sizeof(label), "%u/%u", used, limit);
        const int valueWidth = renderer.getTextWidth(font, label, EpdFontFamily::BOLD);
        if (valueWidth + gap >= width) return;
        const auto fit = renderer.truncatedText(font, name, width - valueWidth - gap);
        renderer.drawText(font, x, y, fit.c_str());
        renderer.drawText(font, x + width - valueWidth, y, label, true, EpdFontFamily::BOLD);
      };
      const int rowY = x3Layout ? 595 - ascent : limitRule + gap;
      drawLimit(tr(STR_STUDY_NEW_CARDS_LABEL), seenNew, newLimit, rowY);
      drawLimit(tr(STR_STUDY_TOTAL_CARDS_LABEL), seenNew + seenReview, reviewLimit,
                rowY + (x3Layout ? 40 : lineHeight));
    }

    const char* status = tr(STR_STUDY_SESSION_CAUGHT_UP);
    if (grants.needsBoth) {
      status = tr(STR_STUDY_GRANT_BOTH);
    } else if (reviewLimitReached()) {
      status = tr(STR_STUDY_REVIEW_LIMIT_REACHED);
    } else if (grants.newCards) {
      status = tr(STR_STUDY_NEW_LIMIT_REACHED);
    }
    renderer.drawLine(x, statusRule, x + width - 1, statusRule);
    drawCentered(font, status, center, statusY, width, EpdFontFamily::BOLD);
  }

  void drawStudyOverview(const GrantOptions& grants, const int64_t time) const {
    const auto area = overviewArea();
    constexpr int font = UI_12_FONT_ID;
#ifdef OMIT_FONTS
    constexpr int numberFont = NOTOSANS_14_FONT_ID;
#else
    constexpr int numberFont = NOTOSANS_18_FONT_ID;
#endif
    const int line = renderer.getLineHeight(font);
    const int numberLine = renderer.getLineHeight(numberFont);
    const int bottom = area.y + area.height;
    // Reference coordinates from docs/design/study-x3-overview.svg.
    const bool x3Layout = renderer.getOrientation() == GfxRenderer::Orientation::Portrait &&
                          renderer.getScreenWidth() == 528 && renderer.getScreenHeight() == 792 &&
                          area.x <= 20 && area.x + area.width >= 508 && area.y <= 12 && bottom >= 744 &&
                          line <= 30 && numberLine <= 51;
    const int x = x3Layout ? 20 : area.x + STUDY_OVERVIEW_MARGIN;
    const int width = x3Layout ? 488 : area.width - 2 * STUDY_OVERVIEW_MARGIN;
    if (width <= 0 || line <= 0 || numberLine <= 0) return;

    const int top = area.y + MARGIN;
    constexpr int cardRadius = 18;
    constexpr int stackOffset = 4;
    constexpr int sectionGap = 20;
    constexpr int verticalPad = 12;
    constexpr int smallGap = 8;
    const int horizontalPad = std::min(22, width / 12);
    const int panelHeight = x3Layout ? 221 : 4 * line + numberLine + 3 * verticalPad + verticalPad / 2;
    int panelY = top;
    char label[80];
    if (sessionOnly || x3Layout || top + numberLine + line + panelHeight + sectionGap + stackOffset * 2 <= bottom) {
      const auto title = renderer.truncatedText(numberFont, reviewTitle(), width, EpdFontFamily::BOLD);
      renderer.drawText(numberFont, x, x3Layout ? 54 - renderer.getTextHeight(numberFont) : top, title.c_str(), true,
                        EpdFontFamily::BOLD);
      std::snprintf(label, sizeof(label), tr(STR_STUDY_DECK_SIZE_FORMAT), static_cast<unsigned>(deckSize));
      renderer.drawText(font, x, x3Layout ? 88 - renderer.getTextHeight(font) : top + numberLine, label);
      const int ruleY = x3Layout ? 101 : top + numberLine + line + smallGap;
      renderer.drawLine(x, ruleY, x + width - 1, ruleY);
      panelY = x3Layout ? 112 : top + numberLine + line + sectionGap;
    }
    if (sessionOnly) {
      constexpr int clockSize = 16;
      const int textOffset = clockSize + smallGap;
      const int noticeHeight = std::max(line, clockSize);
      if (width <= textOffset || panelY + noticeHeight > bottom) return;

      const int clockY = panelY + (noticeHeight - clockSize) / 2;
      drawStudyClock(renderer, x, clockY, clockSize);
      const int textWidth = width - textOffset;
      const auto heading =
          renderer.truncatedText(font, tr(STR_STUDY_CLOCK_UNSET), textWidth, EpdFontFamily::BOLD);
      renderer.drawText(font, x + textOffset, panelY + (noticeHeight - line) / 2, heading.c_str(), true,
                        EpdFontFamily::BOLD);
      if (panelY + noticeHeight + line <= bottom) {
        const auto notice = renderer.truncatedText(font, tr(STR_STUDY_PRACTICE_NOTICE), textWidth);
        renderer.drawText(font, x + textOffset, panelY + noticeHeight, notice.c_str());
      }
      if (book.quizDeck && panelY + noticeHeight + 3 * line <= bottom) {
        renderer.drawText(font, x + textOffset, panelY + noticeHeight + line,
                          book.rateQuiz ? tr(STR_STUDY_RATING_ON) : tr(STR_STUDY_RATING_OFF),
                          true, EpdFontFamily::BOLD);
        const auto rate = renderer.truncatedText(font, tr(STR_STUDY_RATE_AFTER_ANSWERING), textWidth);
        renderer.drawText(font, x + textOffset, panelY + noticeHeight + 2 * line, rate.c_str());
      }
      return;
    }
    if (panelY + panelHeight + 2 * stackOffset > bottom) return;
    const int panelWidth = width - 2 * stackOffset;
    if (panelWidth < 3 * line) return;
    for (int layer = 2; layer >= 0; --layer) {
      const int offset = layer * stackOffset;
      renderer.fillRoundedRect(x + offset, panelY + offset, panelWidth, panelHeight, cardRadius, Color::White);
      renderer.drawRoundedRect(x + offset, panelY + offset, panelWidth, panelHeight, 2, cardRadius, true);
    }
    const char* today = tr(STR_STUDY_TODAY);
    const int tabInset = x3Layout ? 14 : 8;
    const auto tab = renderer.truncatedText(font, today, panelWidth - 2 * tabInset, EpdFontFamily::BOLD);
    const int tabWidth = renderer.getTextWidth(font, tab.c_str(), EpdFontFamily::BOLD) + 2 * tabInset;
    renderer.fillRoundedRect(x, panelY, tabWidth, x3Layout ? 46 : line + verticalPad, cardRadius, true, false,
                             false, true, Color::Black);
    renderer.drawText(font, x + tabInset, x3Layout ? 144 - renderer.getTextHeight(font) : panelY + verticalPad / 2,
                      tab.c_str(), false, EpdFontFamily::BOLD);
    const int contentLeft = x + horizontalPad;
    const int contentRight = x + panelWidth - horizontalPad;
    const int contentWidth = contentRight - contentLeft;
    const int countsY = x3Layout ? 207 - renderer.getTextHeight(numberFont) : panelY + line + 2 * verticalPad;
    const int countsLabelY = x3Layout ? 238 - renderer.getTextHeight(font) : countsY + numberLine;
    const unsigned values[] = {newToday, learningToday, dueToday};
    const StrId names[] = {StrId::STR_STUDY_COLUMN_NEW, StrId::STR_STUDY_COLUMN_LEARNING, StrId::STR_STUDY_COLUMN_DUE};
    const int column = panelWidth / 3;
    for (int i = 0; i < 3; ++i) {
      const int center = x + i * column + column / 2;
      std::snprintf(label, sizeof(label), "%u", values[i]);
      const int valueWidth = renderer.getTextWidth(numberFont, label, EpdFontFamily::BOLD);
      if (valueWidth <= column) {
        renderer.drawText(numberFont, center - valueWidth / 2, countsY, label, true, EpdFontFamily::BOLD);
      }
      const auto name = renderer.truncatedText(font, I18N.get(names[i]), column - 4);
      renderer.drawText(font, center - renderer.getTextWidth(font, name.c_str()) / 2,
                        countsLabelY, name.c_str());
    }
    const int ruleY = x3Layout ? 253 : countsLabelY + line + verticalPad / 2;
    const int limitsY = x3Layout ? 286 - renderer.getTextHeight(font) : ruleY + verticalPad / 2;
    renderer.drawLine(contentLeft, ruleY, contentRight - 1, ruleY);
    const auto drawLimit = [&](const char* name, const unsigned used, const unsigned limit, const int y) {
      std::snprintf(label, sizeof(label), "%u/%u", used, limit);
      const int valueWidth = renderer.getTextWidth(font, label, EpdFontFamily::BOLD);
      if (valueWidth > contentWidth) return;
      renderer.drawText(font, contentRight - valueWidth, y, label, true, EpdFontFamily::BOLD);
      const int labelWidth = contentWidth - valueWidth - smallGap;
      if (labelWidth > 0) {
        const auto fitName = renderer.truncatedText(font, name, labelWidth);
        renderer.drawText(font, contentLeft, y, fitName.c_str());
      }
    };
    drawLimit(tr(STR_STUDY_NEW_CARDS_LABEL), seenNew, newLimit, limitsY);
    drawLimit(tr(STR_STUDY_TOTAL_CARDS_LABEL), seenNew + seenReview, reviewLimit, limitsY + (x3Layout ? 29 : line));

    auto historyArea = area;
    const int testHint = canTest() ? testHintHeight(renderer) : 0;
    const int summaryY = (x3Layout ? 738 - renderer.getTextHeight(font) : bottom - line - smallGap) - testHint;
    const int summaryRuleY = x3Layout ? 706 - testHint : summaryY - smallGap;
    const int historyTop =
        x3Layout ? 387 - renderer.getTextHeight(font) : panelY + panelHeight + 2 * stackOffset + sectionGap;
    if (summaryRuleY > panelY + panelHeight + 2 * stackOffset) {
      renderer.drawLine(x, summaryRuleY, x + width - 1, summaryRuleY);
      if (isUnratedQuiz()) {
        std::snprintf(label, sizeof(label), tr(STR_STUDY_READY_FORMAT), static_cast<unsigned>(deckSize));
      } else if (grants.needsBoth) {
        std::snprintf(label, sizeof(label), "%s", tr(STR_STUDY_GRANT_BOTH));
      } else if (grants.reviews || (!grants.ready && learningToday == 0 && reviewLimitReached())) {
        std::snprintf(label, sizeof(label), "%s", tr(STR_STUDY_REVIEW_LIMIT_REACHED));
      } else if (grants.newCards) {
        std::snprintf(label, sizeof(label), "%s", tr(STR_STUDY_NEW_LIMIT_REACHED));
      } else if (!grants.ready && learningToday == 0) {
        std::snprintf(label, sizeof(label), "%s", tr(STR_STUDY_LEARN_EMPTY));
      } else {
        unsigned waiting = 0;
        if (learningToday != 0) {
          for (size_t i = 0; i < count; ++i) {
            const auto& card = cards[i];
            if ((card.state == State::Learning || card.state == State::Relearning) && !card.interday &&
                card.dueAt > time) {
              ++waiting;
            }
          }
        }
        const unsigned ready = newToday + dueToday + learningToday - waiting;
        if (waiting != 0) {
          std::snprintf(label, sizeof(label), tr(STR_STUDY_READY_AND_WAITING_FORMAT), ready, waiting);
        } else {
          std::snprintf(label, sizeof(label), tr(STR_STUDY_READY_FORMAT), ready);
        }
      }
      const auto summary = renderer.truncatedText(font, label, width, EpdFontFamily::BOLD);
      const int summaryWidth = renderer.getTextWidth(font, summary.c_str(), EpdFontFamily::BOLD);
      renderer.drawText(font, x + (width - summaryWidth) / 2, summaryY, summary.c_str(), true, EpdFontFamily::BOLD);
      historyArea.height = summaryRuleY - area.y - smallGap;
    }
    if (day.end > day.start) drawStudyHistory(historyArea, historyTop, x3Layout);
  }

  void drawStudyHistory(const Rect& area, const int top, const bool x3Layout) const {
    const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int smallLine = renderer.getLineHeight(UI_10_FONT_ID);
    const int bottom = area.y + area.height;
    if (lineHeight <= 0 || smallLine <= 0 || top + 2 * lineHeight > bottom) return;
    const int x = x3Layout ? 20 : area.x + STUDY_OVERVIEW_MARGIN;
    char todayLabel[80];
    std::snprintf(todayLabel, sizeof(todayLabel), tr(STR_STUDY_RATINGS_TODAY_FORMAT), ratingsByDay.back());
    const unsigned streak = streakBeforeToday + (ratingsByDay.back() != 0);
    char streakLabel[80];
    std::snprintf(streakLabel, sizeof(streakLabel), tr(STR_STUDY_STREAK_FORMAT), streak);
    constexpr int gap = 4;
    constexpr int sectionGap = 8;
    constexpr int gridGap = 10;
    constexpr int weekdayGap = 12;
    constexpr int columnGap = 16;
    constexpr int preferredCell = 24;
    constexpr int weeks = HISTORY_WEEKS;
    constexpr int rows = DAYS_PER_WEEK;
#ifdef OMIT_FONTS
    constexpr int numberFont = NOTOSANS_14_FONT_ID;
#else
    constexpr int numberFont = NOTOSANS_18_FONT_ID;
#endif
    constexpr int iconSize = 32;
    constexpr int numberOffset = iconSize + gap;
    const int numberLine = std::max(iconSize, renderer.getLineHeight(numberFont));
    const int width = x3Layout ? 488 : area.width - 2 * STUDY_OVERVIEW_MARGIN;
    const char* streakTitle = tr(STR_STUDY_CURRENT_STREAK);
    const char* ratingsTitle = tr(STR_STUDY_RATINGS_TODAY);
    char streakValue[32];
    std::snprintf(streakValue, sizeof(streakValue),
                  streak == 1 ? tr(STR_STUDY_ONE_DAY_FORMAT) : tr(STR_STUDY_DAYS_FORMAT), streak);
    char ratingsValue[16];
    std::snprintf(ratingsValue, sizeof(ratingsValue), "%u", ratingsByDay.back());
    const char* rateTitle = tr(STR_STUDY_RATE_AFTER_ANSWERING);
    const char* rateValue = book.rateQuiz ? tr(STR_STUDY_RATING_ON) : tr(STR_STUDY_RATING_OFF);
    const int statsWidth =
        numberOffset + std::max({renderer.getTextWidth(UI_12_FONT_ID, ratingsTitle),
                                 renderer.getTextWidth(UI_12_FONT_ID, streakTitle),
                                 renderer.getTextWidth(numberFont, streakValue, EpdFontFamily::BOLD),
                                 renderer.getTextWidth(numberFont, ratingsValue, EpdFontFamily::BOLD)});
    const StrId weekdays[] = {StrId::STR_STUDY_MON, StrId::STR_STUDY_TUE, StrId::STR_STUDY_WED, StrId::STR_STUDY_THU,
                              StrId::STR_STUDY_FRI, StrId::STR_STUDY_SAT, StrId::STR_STUDY_SUN};
    int dayLabelWidth = 0;
    for (const auto id : weekdays) {
      dayLabelWidth = std::max(dayLabelWidth, renderer.getTextWidth(UI_10_FONT_ID, I18N.get(id)));
    }
    const int weekdayX = x + 4;
    const int gridX = std::max(x + 36, weekdayX + dayLabelWidth + weekdayGap);
    const int gridY = x3Layout ? 408 : top + lineHeight + sectionGap;
    const int right = x + width;
    const int preferredStatsX = x + width * 60 / 100;
    const int statsX = x3Layout ? preferredStatsX : std::min(preferredStatsX, right - statsWidth);
    const int minCell = std::max(8, smallLine - gridGap);
    const bool sideBySide = statsX - columnGap - gridX >= weeks * (minCell + gridGap) - gridGap &&
                            right - statsX > numberOffset;
    const int gridRight = sideBySide ? statsX - columnGap : right;
    const int legendBottom = sideBySide ? bottom : bottom - (book.quizDeck ? 3 : 2) * lineHeight - sectionGap;
    const int legendHeight = std::max(smallLine, preferredCell);
    const int legendGap = x3Layout ? 19 : sectionGap;
    const int cell = std::min({preferredCell, (gridRight - gridX + gridGap) / weeks - gridGap,
                               (legendBottom - legendHeight - legendGap - gridY + gridGap) / rows - gridGap});
    if (cell < minCell) {
      renderer.drawText(UI_12_FONT_ID, x, top, todayLabel);
      renderer.drawText(UI_12_FONT_ID, x, top + lineHeight, streakLabel);
      return;
    }
    const char* activity = tr(STR_STUDY_ACTIVITY_HEADING);
    renderer.drawText(UI_12_FONT_ID, x, top, activity, true, EpdFontFamily::BOLD);
    const char* period = tr(STR_STUDY_HISTORY_42_DAYS);
    const int periodWidth = renderer.getTextWidth(UI_10_FONT_ID, period);
    if (renderer.getTextWidth(UI_12_FONT_ID, activity, EpdFontFamily::BOLD) + gap + periodWidth <= width) {
      renderer.drawText(UI_10_FONT_ID, x + width - periodWidth,
                        x3Layout ? 387 - renderer.getTextHeight(UI_10_FONT_ID) : top, period);
    }
    const int labelOffset = x3Layout ? 17 - renderer.getTextHeight(UI_10_FONT_ID) : (cell - smallLine) / 2;
    for (int row = 0; row < rows; ++row) {
      const int labelY = gridY + row * (cell + gridGap) + labelOffset;
      renderer.drawText(UI_10_FONT_ID, weekdayX, labelY, I18N.get(weekdays[row]));
    }
    const auto start = static_cast<time_t>(day.start);
    tm local{};
    const int weekday = localtime_r(&start, &local) ? (local.tm_wday + 6) % 7 : 6;
    const size_t todayCell = HISTORY_DAYS - DAYS_PER_WEEK + weekday;
    const size_t historyOffset = HISTORY_DAYS - 1 - todayCell;
    for (size_t i = 0; i < HISTORY_DAYS; ++i) {
      const int col = i / DAYS_PER_WEEK;
      const int row = i % DAYS_PER_WEEK;
      const int left = gridX + col * (cell + gridGap);
      const int y = gridY + row * (cell + gridGap);
      if (i > todayCell) {
        studyHeatmap::drawCell(renderer, left, y, cell, 0, false);
        const int center = y + cell / 2;
        renderer.drawLine(left + cell / 3, center, left + cell - 1 - cell / 3, center);
        continue;
      }
      const int level = studyHeatmap::level(ratingsByDay[i + historyOffset]);
      studyHeatmap::drawCell(renderer, left, y, cell, level, i == todayCell);
    }
    const int legendY = gridY + rows * (cell + gridGap) - gridGap + legendGap;
    const int legendWidth = gridRight - weekdayX;
    const char* less = tr(STR_STUDY_HEATMAP_LESS);
    const char* more = tr(STR_STUDY_HEATMAP_MORE);
    const int lessWidth = renderer.getTextWidth(UI_10_FONT_ID, less);
    const int moreWidth = renderer.getTextWidth(UI_10_FONT_ID, more);
    constexpr int levels = 5;
    constexpr int maxLegendSwatch = 16;
    const int swatch = std::clamp((legendWidth - lessWidth - moreWidth - (levels + 1) * gap) / levels, 5,
                                  std::max(5, std::min({maxLegendSwatch, smallLine, cell})));
    const int swatchWidth = levels * (swatch + gap) - gap;
    if (lessWidth + moreWidth + swatchWidth + 2 * gap <= legendWidth) {
      const int swatchOffset = (smallLine - swatch) / 2;
      const int legendTextY = x3Layout ? legendY - swatchOffset : legendY;
      const int swatchY = legendTextY + swatchOffset;
      renderer.drawText(UI_10_FONT_ID, weekdayX, legendTextY, less);
      for (int level = 0; level < levels; ++level) {
        studyHeatmap::drawCell(renderer, weekdayX + lessWidth + gap + level * (swatch + gap), swatchY, swatch, level, false);
      }
      renderer.drawText(UI_10_FONT_ID, weekdayX + lessWidth + swatchWidth + 2 * gap, legendTextY, more);
    } else {
      for (int level = 0; level < levels; ++level) {
        studyHeatmap::drawCell(renderer, weekdayX + level * (swatch + gap), legendY, swatch, level, false);
      }
    }
    if (!sideBySide || 2 * (numberLine + lineHeight + gap) > bottom - gridY) {
      const int compactX = sideBySide ? statsX : x;
      const int compactY = sideBySide ? gridY : legendY + legendHeight + sectionGap;
      const auto streakText = renderer.truncatedText(UI_12_FONT_ID, streakLabel, right - compactX);
      const auto ratingsText = renderer.truncatedText(UI_12_FONT_ID, todayLabel, right - compactX);
      renderer.drawText(UI_12_FONT_ID, compactX, compactY, streakText.c_str());
      renderer.drawText(UI_12_FONT_ID, compactX, compactY + lineHeight, ratingsText.c_str());
      if (book.quizDeck && compactY + 3 * lineHeight <= bottom) {
        char status[96];
        std::snprintf(status, sizeof(status), "%s: %s", rateTitle, rateValue);
        const auto fit = renderer.truncatedText(UI_12_FONT_ID, status, right - compactX);
        renderer.drawText(UI_12_FONT_ID, compactX, compactY + 2 * lineHeight, fit.c_str());
      }
      return;
    }

    const int streakY = gridY + gap;
    const int ratingsY = streakY + numberLine + lineHeight + gap;
    studyHeatmap::drawIcon(renderer, icon_study_flame_32, statsX,
                          x3Layout ? 425 : streakY + numberLine / 2 - icon_study_flame_32.opticalCenterY);
    studyHeatmap::drawIcon(renderer, icon_study_check_check_32, statsX,
                          x3Layout ? 516 : ratingsY + numberLine / 2 - icon_study_check_check_32.opticalCenterY);
    const int textX = statsX + numberOffset;
    const auto widestCaption = [&](const int font) {
      return std::max(renderer.getTextWidth(font, streakTitle), renderer.getTextWidth(font, ratingsTitle));
    };
    const int captionFont = widestCaption(UI_12_FONT_ID) <= right - textX ? UI_12_FONT_ID : UI_10_FONT_ID;
    const int captionX = widestCaption(captionFont) <= right - textX ? textX : statsX;
    const auto drawStatText = [&](const int font, const char* text, const int left, const int y,
                                  const EpdFontFamily::Style style) {
      const auto fit = renderer.truncatedText(font, text, right - left, style);
      renderer.drawText(font, left, y, fit.c_str(), true, style);
    };
    const auto digitsFont = [&](const char* text) {
      const int availableWidth = right - textX;
      if (renderer.getTextWidth(numberFont, text, EpdFontFamily::BOLD) <= availableWidth) return numberFont;
      if (renderer.getTextWidth(UI_12_FONT_ID, text, EpdFontFamily::BOLD) <= availableWidth) return UI_12_FONT_ID;
      return UI_10_FONT_ID;
    };
    const int streakFont = digitsFont(streakValue);
    const int ratingsFont = digitsFont(ratingsValue);
    drawStatText(streakFont, streakValue, textX,
                 x3Layout ? 450 - renderer.getTextHeight(streakFont)
                          : streakY + (numberLine - renderer.getLineHeight(streakFont)) / 2,
                 EpdFontFamily::BOLD);
    drawStatText(captionFont, streakTitle, captionX,
                 x3Layout ? 483 - renderer.getTextHeight(captionFont) : streakY + numberLine,
                 EpdFontFamily::REGULAR);
    drawStatText(ratingsFont, ratingsValue, textX,
                 x3Layout ? 542 - renderer.getTextHeight(ratingsFont)
                          : ratingsY + (numberLine - renderer.getLineHeight(ratingsFont)) / 2,
                 EpdFontFamily::BOLD);
    drawStatText(captionFont, ratingsTitle, captionX,
                 x3Layout ? 575 - renderer.getTextHeight(captionFont) : ratingsY + numberLine,
                 EpdFontFamily::REGULAR);
    const int rateY = x3Layout ? 605 : ratingsY + numberLine + lineHeight + gap;
    if (book.quizDeck) {
      const int availableLines = (bottom - rateY) / smallLine;
      if (availableLines > 1) {
        const int valueWidth = renderer.getTextWidth(UI_10_FONT_ID, rateValue, EpdFontFamily::BOLD);
        const int maxValueX = std::max(captionX, right - valueWidth);
        const int inlineWidth = maxValueX - captionX - sectionGap;
        auto titleLines = renderer.wrappedText(UI_10_FONT_ID, rateTitle, inlineWidth, std::min(3, availableLines));
        const bool inlineValue = !titleLines.empty() && !titleLines.back().ends_with("\xe2\x80\xa6");
        if (!inlineValue) {
          titleLines = renderer.wrappedText(UI_10_FONT_ID, rateTitle, right - captionX, std::min(3, availableLines - 1));
        }
        const int valueX = inlineValue
                               ? captionX + renderer.getTextWidth(UI_10_FONT_ID, titleLines.front().c_str()) + sectionGap
                               : captionX;
        int textY = rateY;
        for (const auto& titleLine : titleLines) {
          renderer.drawText(UI_10_FONT_ID, captionX, textY, titleLine.c_str());
          textY += smallLine;
        }
        drawStatText(UI_10_FONT_ID, rateValue, valueX, inlineValue ? rateY : textY, EpdFontFamily::BOLD);
      }
    }
  }

  bool loadRatings(const int64_t currentTime) {
    const auto filename = book.progressPath();
    auto progress = Storage.open(filename.c_str());
    if (!progress) return !Storage.exists(filename.c_str());
    if (progress.isDirectory()) return false;
    HalFile source;
    int openChapter = -1;
    lessonProgress::Reader reader(std::move(progress));
    lessonProgress::LimitOverrides overrides;
    size_t budget = std::numeric_limits<size_t>::max();
    size_t unmatched = count;
    std::array<int64_t, HISTORY_DAYS> dayStarts;
    dayStarts.back() = day.start;
    for (size_t i = dayStarts.size() - 1; i > 0; --i) {
      dayStarts[i - 1] = lessonProgress::studyDay(dayStarts[i] - 1).start;
    }
    // The reader walks the journal backwards. Keep older streak days without expanding the heatmap.
    auto olderDay = lessonProgress::studyDay(dayStarts.front() - 1);
    unsigned olderStreak = 0;
    while (const auto record = reader.next(budget)) {
      const bool today = day.contains(record->ratedAt);
      if (record->grant || record->limit) {
        overrides.observe(*record, day);
        continue;
      }
      const auto firstSlash = record->key.find('/');
      if (firstSlash == std::string_view::npos || record->key.substr(0, firstSlash) != book.bookId) continue;
      if (today) countDailyUse(record->dailyUse);
      const auto secondSlash = record->key.find('/', firstSlash + 1);
      if (secondSlash == std::string_view::npos) continue;
      const auto chapterId = record->key.substr(firstSlash + 1, secondSlash - firstSlash - 1);
      const bool inChapter = !chapterIndex || chapterId == book.chapters[*chapterIndex].id;
      if (inChapter && record->ratedAt >= dayStarts.front() && record->ratedAt <= currentTime) {
        const auto end = std::upper_bound(dayStarts.begin(), dayStarts.end(), record->ratedAt);
        ++ratingsByDay[end - dayStarts.begin() - 1];
      } else if (inChapter && olderDay.contains(record->ratedAt)) {
        ++olderStreak;
        olderDay = lessonProgress::studyDay(olderDay.start - 1);
      }
      if (unmatched == 0) continue;
      const auto cardId = record->key.substr(secondSlash + 1);
      const auto hash = reviewKeyHash(record->key);
      const auto first = std::lower_bound(cards.get(), cards.get() + count, hash,
                                          [](const Entry& entry, uint32_t key) { return entry.hash < key; });
      for (auto entry = first; entry != cards.get() + count && entry->hash == hash; ++entry) {
        const auto& chapter = book.chapters[entry->chapter];
        if (chapterId != chapter.id || entry->state != State::New) continue;
        if (openChapter != entry->chapter) {
          if (source) source.close();
          const auto path = bookPath(book.root, book.reviewSource(chapter));
          if (path.isEmpty() || !Storage.openFileForRead("FlashcardReview", path.c_str(), source)) return false;
          openChapter = entry->chapter;
        }
        std::string_view tag;
        if (!source.seekSet(entry->offset) || readLine(source, line, tag) != LineStatus::Ok ||
            !removeStudyComments(source, line, tag)) {
          return false;
        }
        if (attribute(tag, "id") != cardId) continue;
        --unmatched;
        entry->dueAt = record->dueAt;
        entry->rating = static_cast<uint8_t>(record->rating);
        switch (record->stage) {
          case lessonProgress::Stage::Review:
            entry->state = record->dueAt > currentTime ? State::Future : State::Due;
            break;
          case lessonProgress::Stage::Learning:
            entry->state = State::Learning;
            break;
          case lessonProgress::Stage::Relearning:
            entry->state = State::Relearning;
            break;
        }
        if (record->stage != lessonProgress::Stage::Review) {
          entry->interday = record->dueAt >= lessonProgress::studyDay(record->ratedAt).end;
          if (entry->interday) entry->dueAt = lessonProgress::studyDay(record->dueAt).start;
        }
        break;
      }
    }
    for (size_t i = HISTORY_DAYS - 1; i > 0 && ratingsByDay[i - 1] != 0; --i) {
      ++streakBeforeToday;
    }
    if (streakBeforeToday == HISTORY_DAYS - 1) streakBeforeToday += olderStreak;
    const auto limits = overrides.effective(SETTINGS.studyDailyLimits);
    newLimit = limits.newCards;
    reviewLimit = limits.reviews;
    return !reader.failed();
  }

  bool prepare(const int64_t currentTime) {
    if (currentTime != 0) {
      day = lessonProgress::studyDay(currentTime);
      if (!day.contains(currentTime)) return false;
    }
    size_t capacity = 0;
    // An unscheduled practice session uses no deck-wide review budget.
    const auto practiceChapter = currentTime == 0 ? chapterIndex : std::nullopt;
    if (!scanCards(nullptr, 0, capacity, practiceChapter)) return false;
    if (capacity == 0) return true;
    cards = makeUniqueNoThrow<Entry[]>(capacity);
    if (!cards || !scanCards(cards.get(), capacity, count, practiceChapter) || count != capacity) return false;
    scannedCount = count;
    deckSize = std::count_if(cards.get(), cards.get() + count,
                             [this](const Entry& entry) { return includesChapter(entry.chapter); });
    if (currentTime != 0) {
      std::sort(cards.get(), cards.get() + count, [](const Entry& a, const Entry& b) { return a.hash < b.hash; });
      if (!loadRatings(currentTime)) return false;
    }
    std::sort(cards.get(), cards.get() + count, [this](const Entry& a, const Entry& b) {
      const bool aIncluded = includesChapter(a.chapter);
      if (aIncluded != includesChapter(b.chapter)) return aIncluded;
      if (a.state != b.state) return a.state < b.state;
      if (a.state == State::Due && a.rating != b.rating) return a.rating < b.rating;
      if ((a.state == State::Learning || a.state == State::Relearning || a.state == State::Due) &&
          a.dueAt != b.dueAt) return a.dueAt < b.dueAt;
      if (a.chapter != b.chapter) return a.chapter < b.chapter;
      return a.offset < b.offset;
    });
    count = std::find_if(cards.get(), cards.get() + count, [this](const Entry& entry) {
              return !includesChapter(entry.chapter) || entry.state == State::Future;
            }) -
            cards.get();
    updateOverviewCounts(currentTime);
    return true;
  }

  void updateOverviewCounts(const int64_t currentTime) {
    unsigned unseen = 0;
    unsigned reviewCandidates = 0;
    learningToday = 0;
    nextLearningAt = 0;
    for (size_t i = 0; i < count; ++i) {
      const auto state = cards[i].state;
      if (state == State::New) ++unseen;
      if ((state == State::Learning || state == State::Relearning) && !cards[i].interday) ++learningToday;
      if ((state == State::Learning || state == State::Relearning) &&
          (nextLearningAt == 0 || cards[i].dueAt < nextLearningAt)) {
        nextLearningAt = cards[i].dueAt;
      }
      if (dailyUse(cards[i]) == lessonProgress::DailyUse::Review && cards[i].dueAt <= currentTime) ++reviewCandidates;
    }
    dueToday = std::min(remainingReviews(), reviewCandidates);
    // Reserve today's review slots across the deck, even when studying one chapter.
    for (size_t i = count; i < scannedCount; ++i) {
      const auto& card = cards[i];
      if (dailyUse(card) == lessonProgress::DailyUse::Review && card.dueAt <= currentTime) ++reviewCandidates;
    }
    newBudget = seenNew + remainingReviews() - std::min(remainingReviews(), reviewCandidates);
    const auto newCeiling = std::min(newLimit, newBudget);
    newToday = std::min(unseen, newCeiling - std::min(seenNew, newCeiling));
  }
};

class InteractiveBookIndexActivity::QuizTestActivity final : public Activity, private UiAppHost {
 public:
  QuizTestActivity(InteractiveBookIndexActivity& book, const std::optional<size_t> chapterIndex)
      : Activity("QuizTest", book.renderer, book.mappedInput), UiAppHost(book.renderer), book(book),
        chapterIndex(chapterIndex) {}

  void onEnter() override {
    Activity::onEnter();
    resetUi();
    app.on(ACTION_STEP, [](const freeink::ui::ActionEvent& event, void* context) {
      static_cast<QuizTestActivity*>(context)->adjustDuration(event.value);
    }, this);
    app.on(ACTION_START, [](const freeink::ui::ActionEvent&, void* context) {
      auto& self = *static_cast<QuizTestActivity*>(context);
      self.app.clearTapFlash();
      self.startTest();
    }, this);
    app.on(ACTION_BACK, [](const freeink::ui::ActionEvent&, void*) { finish(); }, this);
    app.setScreen([](UiScreen& ui, void* context) { static_cast<QuizTestActivity*>(context)->buildScreen(ui); }, this);
    requestUpdate();
  }

  void loop() override {
    const auto touch = routeTouch(mappedInput);
    if (touch.routed && app.invalidated()) requestUpdate();
    if (touch) return;
    using Button = MappedInputManager::Button;
    if (mappedInput.wasReleased(Button::Back)) {
      finish();
      return;
    }
    if (screen != Screen::Setup) return;
    if (mappedInput.wasReleased(Button::Confirm)) {
      startTest();
      return;
    }
    buttonNavigator.onPrevious([this] { adjustDuration(-1); });
    buttonNavigator.onNext([this] { adjustDuration(1); });
  }

  void render(RenderLock&&) override {
    renderer.clearScreen();
    const auto& metrics = UITheme::getInstance().getMetrics();
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight},
                   tr(STR_STUDY_TEST_TITLE));
    renderUi();
    if (!mappedInput.hasTouch()) {
      if (screen == Screen::Setup) {
        const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_STUDY_TEST_START), "-", "+");
        GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
      } else {
        GUI.drawButtonHints(renderer, tr(STR_BACK), "", "", "");
      }
    }
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  }

 private:
  enum class Screen : uint8_t { Setup, Questions, Results, Empty, Failed };
  struct Entry {
    size_t offset;
    uint16_t chapter;
    uint8_t correct;
    uint8_t choice;
  };

  static constexpr int MIN_MINUTES = 1;
  static constexpr int MAX_MINUTES = 60;
  static constexpr freeink::ui::ActionId ACTION_STEP = 1;
  static constexpr freeink::ui::ActionId ACTION_START = 2;
  static constexpr freeink::ui::ActionId ACTION_BACK = 3;
  InteractiveBookIndexActivity& book;
  const std::optional<size_t> chapterIndex;
  ButtonNavigator buttonNavigator;
  int durationMinutes = 10;
  InteractiveMarkdownLine line;
  FlashcardActivity::TestQuestion question;
  std::unique_ptr<Entry[]> entries;
  size_t position = 0;
  unsigned correct = 0;
  unsigned unanswered = 0;
  Screen screen = Screen::Setup;

  void buildScreen(UiScreen& ui) {
    ui.setContentMarginFromScreen(safeAreaContentMargin(renderer));
    if (mappedInput.hasTouch()) {
      const freeink::ui::FooterAction actions[] = {{tr(STR_BACK), ACTION_BACK}, {tr(STR_STUDY_TEST_START), ACTION_START}};
      ui.footer(actions, screen == Screen::Setup ? 2 : 1);
    }
    switch (screen) {
      case Screen::Setup:
        drawDuration(ui);
        break;
      case Screen::Questions:
        break;
      case Screen::Results: {
        char summary[112];
        std::snprintf(summary, sizeof(summary), tr(STR_STUDY_TEST_RESULTS), correct,
                      static_cast<unsigned>(question.total), unanswered);
        ui.textArea({.text = summary, .style = ui.theme().bodyText, .showCaret = false});
        break;
      }
      case Screen::Empty:
        ui.centeredText(tr(STR_STUDY_TEST_EMPTY), ui.theme().bodyText);
        break;
      case Screen::Failed:
        ui.centeredText(tr(STR_ERROR_GENERAL_FAILURE), ui.theme().bodyText);
        break;
    }
  }

  void adjustDuration(const int step) {
    if (screen != Screen::Setup) return;
    const int clamped = std::clamp(durationMinutes + step, MIN_MINUTES, MAX_MINUTES);
    if (clamped == durationMinutes) return;
    RenderLock lock(*this);
    durationMinutes = clamped;
    lock.unlock();
    requestUpdate();
  }

  void drawDuration(UiScreen& ui) const {
    constexpr int clockSize = 24;
    constexpr int gap = 8;
    const auto area = ui.contentRect();
    const int buttonSize = std::min(44, area.width / 5);
    const int titleHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int groupHeight = titleHeight + clockSize + buttonSize + 2 * gap;
    const int maxValueWidth = area.width - 2 * buttonSize - 2 * gap;
    if (buttonSize <= 0 || maxValueWidth <= 0 || area.height < groupHeight) return;
    const int center = area.x + area.width / 2;
    const int top = area.y + (area.height - groupHeight) / 2;
    const auto title = renderer.truncatedText(UI_12_FONT_ID,
        chapterIndex ? book.chapters[*chapterIndex].title.c_str() : tr(STR_STUDY_TEST_ALL_QUIZZES), area.width);
    renderer.drawText(UI_12_FONT_ID, center - renderer.getTextWidth(UI_12_FONT_ID, title.c_str()) / 2,
                      top, title.c_str());
    drawStudyClock(renderer, center - clockSize / 2, top + titleHeight + gap, clockSize);
    char value[32];
    std::snprintf(value, sizeof(value), tr(STR_STUDY_TEST_MINUTES), static_cast<unsigned>(durationMinutes));
    const auto readout = renderer.truncatedText(UI_12_FONT_ID, value, maxValueWidth, EpdFontFamily::BOLD);
    const int valueWidth = renderer.getTextWidth(UI_12_FONT_ID, readout.c_str(), EpdFontFamily::BOLD);
    const int y = top + titleHeight + clockSize + 2 * gap;
    const int valueX = center - valueWidth / 2;
    using freeink::ui::Rect;
    ui.button({.label = "-", .action = ACTION_STEP, .value = -1, .enabled = durationMinutes > MIN_MINUTES},
              Rect{static_cast<int16_t>(valueX - gap - buttonSize), static_cast<int16_t>(y),
                   static_cast<int16_t>(buttonSize), static_cast<int16_t>(buttonSize)});
    renderer.drawText(UI_12_FONT_ID, valueX, y + (buttonSize - titleHeight) / 2, readout.c_str(), true, EpdFontFamily::BOLD);
    ui.button({.label = "+", .action = ACTION_STEP, .value = 1, .enabled = durationMinutes < MAX_MINUTES},
              Rect{static_cast<int16_t>(valueX + valueWidth + gap), static_cast<int16_t>(y),
                   static_cast<int16_t>(buttonSize), static_cast<int16_t>(buttonSize)});
  }

  void setScreen(const Screen next) {
    RenderLock lock(*this);
    screen = next;
    lock.unlock();
    requestUpdate();
  }

  bool scan(Entry* output, const size_t capacity, size_t& found) {
    found = 0;
    const size_t first = chapterIndex.value_or(0);
    const size_t end = chapterIndex ? first + 1 : book.count;
    for (size_t index = first; index < end; ++index) {
      const auto& chapter = book.chapters[index];
      if (chapter.quiz.isEmpty()) continue;
      const auto path = bookPath(book.root, chapter.quiz);
      HalFile file;
      if (path.isEmpty() || !Storage.openFileForRead("QuizTest", path.c_str(), file)) return false;
      StudyCodeFence fence;
      std::string_view closeTag;
      std::string_view text;
      while (file.position() < file.size()) {
        const auto offset = file.position();
        if (readLine(file, line, text) != LineStatus::Ok) return false;
        if (closeTag.empty() && (updateCodeFence(text, fence) || fence.length || codeIndentPrefix(text))) continue;
        if (!removeStudyComments(file, line, text)) return false;
        if (!closeTag.empty()) {
          if (text == closeTag) closeTag = {};
          continue;
        }
        if (text.starts_with("<cp-card ")) {
          closeTag = "</cp-card>";
          continue;
        }
        if (!text.starts_with("<cp-quiz ")) continue;
        closeTag = "</cp-quiz>";
        const auto answer = attribute(text, "answer");
        if (!validId(attribute(text, "id")) || answer.size() != 1 || answer.front() < 'A' || answer.front() > 'D') {
          return false;
        }
        if (output) {
          if (found >= capacity) return false;
          output[found] = {offset, static_cast<uint16_t>(index), static_cast<uint8_t>(answer.front() - 'A'),
                           FlashcardActivity::TestQuestion::UNANSWERED};
        }
        ++found;
      }
      if (!closeTag.empty()) return false;
    }
    return true;
  }

  void startTest() {
    if (screen != Screen::Setup) return;
    size_t count = 0;
    if (!scan(nullptr, 0, count) || count > std::numeric_limits<size_t>::max() / sizeof(Entry)) {
      setScreen(Screen::Failed);
      return;
    }
    if (count == 0) {
      setScreen(Screen::Empty);
      return;
    }
    entries = makeUniqueNoThrow<Entry[]>(count);
    size_t scanned = 0;
    if (!entries || !scan(entries.get(), count, scanned) || scanned != count) {
      entries.reset();
      setScreen(Screen::Failed);
      return;
    }
    {
      RenderLock lock(*this);
      question.total = count;
      question.durationMs = static_cast<uint32_t>(durationMinutes) * 60000U;
      screen = Screen::Questions;
    }
    openQuestion();
  }

  void showResults() {
    unsigned correctCount = 0;
    unsigned unansweredCount = 0;
    for (size_t index = 0; index < question.total; ++index) {
      correctCount += entries[index].choice == entries[index].correct;
      unansweredCount += entries[index].choice == FlashcardActivity::TestQuestion::UNANSWERED;
    }
    RenderLock lock(*this);
    correct = correctCount;
    unanswered = unansweredCount;
    entries.reset();
    screen = Screen::Results;
    lock.unlock();
    requestUpdate();
  }

  void openQuestion() {
    if (question.remainingSeconds(millis()) == 0) {
      showResults();
      return;
    }
    const auto& entry = entries[position];
    const auto& chapter = book.chapters[entry.chapter];
    const auto path = bookPath(book.root, chapter.quiz);
    question.position = position + 1;
    question.choice = entry.choice;
    auto child = path.isEmpty()
                     ? nullptr
                     : readInteraction(renderer, mappedInput, book.root, path.c_str(), {}, line, entry.offset,
                                       position != 0, position + 1 < question.total, FlashcardActivity::Mode::Test,
                                       nullptr, lessonProgress::Card::Review, {}, lessonProgress::DailyUse::None, {},
                                       &question);
    if (!child) {
      entries.reset();
      setScreen(Screen::Failed);
      return;
    }
    app.clearTapFlash();
    startActivityForResult(std::move(child), [this](const ActivityResult& result) {
      entries[position].choice = question.choice;
      const auto* turn = std::get_if<LessonTurn>(&result.data);
      if (turn && *turn == LessonTurn::Next && position + 1 < question.total) {
        ++position;
        openQuestion();
      } else if (turn && *turn == LessonTurn::Previous && position != 0) {
        --position;
        openQuestion();
      } else {
        showResults();
      }
    });
  }
};

InteractiveBookIndexActivity::InteractiveBookIndexActivity(GfxRenderer& renderer, MappedInputManager& input,
                                                           std::string indexPath)
    : UiListActivity("InteractiveBookIndex", renderer, input),
      indexPath(std::move(indexPath)),
      root(this->indexPath.substr(0, this->indexPath.find_last_of('/') + 1)) {}

bool InteractiveBookIndexActivity::isBook(const std::string& path) {
  if (std::string_view(path).substr(path.find_last_of('/') + 1) != "index.md") return false;
  HalFile file;
  char header[128];
  return Storage.openFileForRead("InteractiveBook", path, file) && !readBookId(file, header, sizeof(header)).empty();
}

bool InteractiveBookIndexActivity::readTitle(const std::string& path, String& title, BookKind& kind) {
  HalFile file = Storage.open(path.c_str());
  char header[128];
  if (!file || file.isDirectory() || readBookId(file, header, sizeof(header), &kind).empty()) {
    return false;
  }
  title.remove(0);
  auto line = makeUniqueNoThrow<InteractiveMarkdownLine>();
  if (!line) return false;
  std::string_view text;
  while (readLine(file, *line, text) == LineStatus::Ok) {
    if (text.empty()) continue;
    if (text.starts_with("# ") && title.isEmpty()) {
      if (!title.concat(text.data() + 2, text.size() - 2)) return false;
      continue;
    }
    return text.starts_with("<cp-chapter ") && text.ends_with("/>");
  }
  return false;
}

std::string InteractiveBookIndexActivity::progressPathForIndex(const std::string& path) {
  HalFile file;
  if (!Storage.openFileForRead("StudyLibrary", path, file)) return {};
  char header[128];
  BookKind kind = BookKind::Interactive;
  const auto id = readBookId(file, header, sizeof(header), &kind);
  if (id.empty()) return {};
  return lessonProgress::path(path.substr(0, path.find_last_of('/') + 1),
                              kind == BookKind::Quiz ? std::string(id) + "-quiz" : std::string(id));
}

bool InteractiveBookIndexActivity::loadIndex() {
  HalFile file;
  if (!Storage.openFileForRead("InteractiveBook", indexPath, file)) return false;
  char header[128];
  BookKind kind = BookKind::Interactive;
  bookId = readBookId(file, header, sizeof(header), &kind);
  if (bookId.empty()) return false;
  flashcards = kind == BookKind::Flashcards;
  quizDeck = kind == BookKind::Quiz;
  rateQuiz = quizDeck && Storage.exists((root + ".quiz-rating").c_str());
  quizChapterCount = 0;
  const size_t body = file.position();
  auto line = makeUniqueNoThrow<InteractiveMarkdownLine>();
  if (!line) return false;
  std::string_view text;
  size_t capacity = 0;
  // FreeInk list actions carry a signed 16-bit row index.
  const size_t maxChapters = static_cast<size_t>(std::numeric_limits<int16_t>::max()) + 1 - ((flashcards || quizDeck) ? 2 : 0);
  for (auto status = readLine(file, *line, text); status != LineStatus::End; status = readLine(file, *line, text)) {
    if (status != LineStatus::Ok) return false;
    if (text.starts_with("<cp-chapter ") && ++capacity > maxChapters) return false;
  }
  if (capacity == 0 || !file.seekSet(body)) return false;
  chapters = makeUniqueNoThrow<Chapter[]>(capacity);
  if (!chapters) return false;
  for (auto status = readLine(file, *line, text); status != LineStatus::End; status = readLine(file, *line, text)) {
    if (status != LineStatus::Ok) return false;
    if (text.empty()) continue;
    if (text.starts_with("# ") && title.isEmpty()) {
      if (!title.concat(text.data() + 2, text.size() - 2)) return false;
      continue;
    }
    if (!text.starts_with("<cp-chapter ") || !text.ends_with("/>") || count == capacity) return false;
    const auto id = attribute(text, "id");
    const auto label = attribute(text, "title");
    const auto source = attribute(text, "src");
    const auto quiz = attribute(text, "quiz");
    const auto cards = attribute(text, "flashcards");
    if ((quizDeck && (quiz.empty() || !source.empty() || !cards.empty())) ||
        !validId(id) || label.empty() || (source.empty() && (flashcards || (quiz.empty() && cards.empty()))) ||
        (!source.empty() && (!isMarkdownReference(source) || source == "index.md")) ||
        (!quiz.empty() && (!isMarkdownReference(quiz) || quiz == "index.md" || quiz == source)) ||
        (!cards.empty() && (!isMarkdownReference(cards) || cards == "index.md" || cards == source || cards == quiz))) {
      return false;
    }
    for (size_t i = 0; i < count; ++i) {
      if (chapters[i].id == id) return false;
    }
    auto& chapter = chapters[count];
    chapter.id = id;
    if (!chapter.title.concat(label.data(), label.size()) ||
        (!source.empty() && !chapter.source.concat(source.data(), source.size())) ||
        (!quiz.empty() && !chapter.quiz.concat(quiz.data(), quiz.size())) ||
        (!cards.empty() && !chapter.cards.concat(cards.data(), cards.size()))) return false;
    if (!flashcards && !quiz.empty()) ++quizChapterCount;
    ++count;
  }
  // Mixed books with quizzes use one extra row for the whole-book test.
  return count == capacity && (quizChapterCount == 0 || quizDeck || count < maxChapters);
}

void InteractiveBookIndexActivity::onEnter() {
  {
    RenderLock lock(*this);
    if (!loadIndex()) {
      count = 0;
      quizChapterCount = 0;
      chapters.reset();
    }
  }
  UiListActivity::onEnter();
}

int InteractiveBookIndexActivity::leadingRows() const {
  if (count == 0 || quizChaptersOnly) return 0;
  if (flashcards || quizDeck) return 2;
  return quizChapterCount != 0 ? 1 : 0;
}

int InteractiveBookIndexActivity::listCount() const {
  if (quizChaptersOnly) return static_cast<int>(quizChapterCount);
  return static_cast<int>(count) + leadingRows();
}

size_t InteractiveBookIndexActivity::quizChapterIndex(size_t row) const {
  for (size_t index = 0; index < count; ++index) {
    if (chapters[index].quiz.isEmpty()) continue;
    if (row == 0) return index;
    --row;
  }
  return count;
}

const char* InteractiveBookIndexActivity::headerTitle() const {
  if (quizChaptersOnly) return tr(STR_STUDY_TEST_ALL_QUIZZES);
  return title.isEmpty() ? tr(STR_SELECT_CHAPTER) : title.c_str();
}

void InteractiveBookIndexActivity::buildScreen(UiScreen& screen) {
  auto margin = safeAreaContentMargin(renderer);
  if (quizChapterCount != 0) margin.bottom += testHintHeight(renderer);
  screen.setContentMarginFromScreen(margin);
  if (count == 0) {
    screen.centeredText(tr(STR_ERROR_GENERAL_FAILURE), screen.theme().bodyText);
    return;
  }
  auto props = makeListProps();
  props.rowProviderCtx = this;
  props.rowProvider = [](void* context, uint16_t index, freeink::ui::ListItem& item) {
    const auto& self = *static_cast<const InteractiveBookIndexActivity*>(context);
    if (self.quizChaptersOnly) {
      const size_t chapterIndex = self.quizChapterIndex(index);
      if (chapterIndex >= self.count) return;
      if (index == 0) item.sectionHeading = tr(STR_STUDY_CHAPTERS_SECTION);
      item.label = self.chapters[chapterIndex].title.c_str();
      item.actionValue = static_cast<int16_t>(index);
      return;
    }
    const int firstChapter = self.leadingRows();
    if (firstChapter != 0 && index == 0) item.sectionHeading = tr(STR_BOOK);
    if ((self.flashcards || self.quizDeck) && index == 0) {
      item.label = tr(STR_STUDY_WHOLE_DECK);
      item.icon = self.quizDeck ? listIconFor(UIIcon::Text) : freeink::ui::bitmapFromIcon(icon_playing_cards_fan_24);
    } else if ((self.flashcards || self.quizDeck) && index == 1) {
      item.label = self.quizDeck ? tr(STR_SETTINGS_TITLE) : tr(STR_STUDY_LIMITS);
      item.icon = freeink::ui::bitmapFromIcon(icon_settings_24);
    } else if (self.quizChapterCount != 0 && index == 0) {
      item.label = tr(STR_STUDY_TEST_ALL_QUIZZES);
      item.icon = listIconFor(UIIcon::Text);
    } else {
      if (index == firstChapter) item.sectionHeading = tr(STR_STUDY_CHAPTERS_SECTION);
      item.label = self.chapters[index - firstChapter].title.c_str();
    }
    item.actionValue = static_cast<int16_t>(index);
  };
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  syncListViewport(screen, props);
  screen.list(props);
}

bool InteractiveBookIndexActivity::canTestRow(const int index) const {
  if (quizChapterCount == 0 || index < 0 || index >= listCount()) return false;
  return quizChaptersOnly || index == 0 || (index >= leadingRows() && !chapters[index - leadingRows()].quiz.isEmpty());
}

bool InteractiveBookIndexActivity::handleCustomInput() {
  const int selected = activeNav().selected;
  switch (pollTestHold(mappedInput, canTestRow(selected), testHoldPending)) {
    case TestHold::Ignore:
      return false;
    case TestHold::Pending:
      return true;
    case TestHold::Move:
      moveSelectionTo(mappedInput.isNavDirectionSwapped() ? ButtonNavigator::previousIndex(selected, listCount())
                                                         : ButtonNavigator::nextIndex(selected, listCount()));
      return true;
    case TestHold::Open:
      if (canTestRow(selected)) {
        std::optional<size_t> chapter;
        if (quizChaptersOnly) chapter = quizChapterIndex(static_cast<size_t>(selected));
        else if (selected != 0) chapter = static_cast<size_t>(selected - leadingRows());
        openTest(chapter, TestReturn::List);
      }
      return true;
  }
  return false;
}

void InteractiveBookIndexActivity::drawFooter() {
  UiListActivity::drawFooter();
  if (canTestRow(activeNav().selected)) {
    drawTestHoldHint(renderer, UITheme::getInstance().getScreenSafeArea(renderer, !BaseTheme::buttonHintsHidden()));
  }
}

std::string InteractiveBookIndexActivity::progressPath() const {
  return lessonProgress::path(root, quizDeck ? bookId + "-quiz" : bookId);
}

const String& InteractiveBookIndexActivity::reviewSource(const Chapter& chapter) const {
  return quizDeck ? chapter.quiz : chapter.reviewSource();
}

void InteractiveBookIndexActivity::openStudyLimits(const bool returnToOverview) {
  auto settings = makeUniqueNoThrow<StudyLimitSettingsActivity>(renderer, mappedInput, progressPath(), title,
      quizDeck ? &rateQuiz : nullptr, quizDeck ? root + ".quiz-rating" : std::string{});
  if (!settings) return;
  app.clearTapFlash();
  startActivityForResult(std::move(settings), [this, returnToOverview](const ActivityResult&) {
    if (returnToOverview) openReview(std::nullopt);
  });
}

void InteractiveBookIndexActivity::openReview(const std::optional<size_t> chapterIndex) {
  auto review = makeUniqueNoThrow<ReviewActivity>(*this, chapterIndex);
  if (!review) return;
  app.clearTapFlash();
  startActivityForResult(std::move(review), [this, chapterIndex](const ActivityResult& result) {
    const auto* menu = std::get_if<MenuResult>(&result.data);
    if (menu && menu->action == ReviewActivity::BROWSE_ACTION) {
      if (quizDeck && !chapterIndex && count > 1) {
        RenderLock lock(*this);
        browseQuizChapters = true;
        lock.unlock();
        requestUpdate();
      } else {
        openChapter(chapterIndex.value_or(0), true);
      }
    } else if (menu && menu->action == ReviewActivity::SETTINGS_ACTION) {
      openStudyLimits(true);
    } else if (menu && menu->action == ReviewActivity::OVERVIEW_ACTION) {
      openReview(chapterIndex);
    } else if (menu && menu->action == ReviewActivity::TEST_ACTION) {
      openTest(chapterIndex, TestReturn::Overview);
    }
  });
}

void InteractiveBookIndexActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  if (quizChaptersOnly) {
    openChapter(quizChapterIndex(static_cast<size_t>(index)), false);
  } else if (!flashcards && !quizDeck) {
    if (quizChapterCount != 0 && index == 0) {
      RenderLock lock(*this);
      closeRouting();
      app.clearTapFlash();
      quizChaptersOnly = true;
      moveSelectionTo(0);
    } else {
      openChapter(static_cast<size_t>(index - leadingRows()), false);
    }
  } else if (index == 0) {
    {
      RenderLock lock(*this);
      browseQuizChapters = false;
    }
    openReview(std::nullopt);
  } else if (index == 1) {
    openStudyLimits(false);
  } else if (browseQuizChapters) {
    openChapter(static_cast<size_t>(index - 2), false);
  } else {
    openReview(static_cast<size_t>(index - 2));
  }
}

void InteractiveBookIndexActivity::onBackButton() {
  if (!quizChaptersOnly) {
    UiListActivity::onBackButton();
    return;
  }
  RenderLock lock(*this);
  closeRouting();
  quizChaptersOnly = false;
  testHoldPending = false;
  moveSelectionTo(0);
}

void InteractiveBookIndexActivity::openTest(const std::optional<size_t> chapterIndex, const TestReturn resume) {
  auto test = makeUniqueNoThrow<QuizTestActivity>(*this, chapterIndex);
  if (!test) return;
  app.clearTapFlash();
  startActivityForResult(std::move(test), [this, chapterIndex, resume](const ActivityResult&) {
    switch (resume) {
      case TestReturn::List:
        break;
      case TestReturn::Overview:
        openReview(chapterIndex);
        break;
      case TestReturn::Chapter:
        if (chapterIndex) openChapter(*chapterIndex, false);
        break;
    }
  });
}

void InteractiveBookIndexActivity::openChapter(const size_t chapterIndex, const bool returnToOverview) {
  if (chapterIndex >= count) return;
  const auto& chapter = chapters[chapterIndex];
  const std::string key = bookId + "/" + chapter.id;
  std::unique_ptr<Activity> child;
  if (quizDeck || quizChaptersOnly) {
    auto path = bookPath(root, chapter.quiz);
    if (path.isEmpty()) return;
    child = makeUniqueNoThrow<InteractiveBookActivity>(renderer, mappedInput, root, std::move(path), key,
                                                       InteractiveBookActivity::Content::Quiz);
  } else if (chapter.quiz.isEmpty() && chapter.cards.isEmpty()) {
    auto path = bookPath(root, chapter.source);
    if (path.isEmpty()) return;
    child = makeUniqueNoThrow<InteractiveBookActivity>(renderer, mappedInput, root, std::move(path), key);
  } else {
    child = makeUniqueNoThrow<ChapterMenuActivity>(renderer, mappedInput, root, chapter.title, key, chapter.source,
                                                  chapter.cards, chapter.quiz);
  }
  if (!child) return;
  app.clearTapFlash();
  startActivityForResult(std::move(child), [this, chapterIndex, returnToOverview](const ActivityResult& result) {
    const auto* menu = std::get_if<MenuResult>(&result.data);
    if (menu && menu->action == CHAPTER_TEST_ACTION) {
      openTest(chapterIndex, TestReturn::Chapter);
    } else if (returnToOverview) {
      openReview(count == 1 ? std::nullopt : std::optional<size_t>{chapterIndex});
    }
  });
}

InteractiveBookActivity::InteractiveBookActivity(GfxRenderer& renderer, MappedInputManager& input, std::string root,
                                                 String path, std::string chapterKey, const Content contentType)
    : Activity("InteractiveBook", renderer, input),
      root(std::move(root)),
      path(std::move(path)),
      chapterKey(std::move(chapterKey)),
      contentType(contentType) {}

void InteractiveBookActivity::onEnter() {
  Activity::onEnter();
  {
    RenderLock lock(*this);
    loadReadingPosition();
  }
  requestUpdate();
}

void InteractiveBookActivity::onExit() {
  saveReadingPosition();
  Activity::onExit();
}

void InteractiveBookActivity::prepareForSleep() { saveReadingPosition(); }

std::string InteractiveBookActivity::readingPositionPath() const {
  std::string result = path.c_str();
  const auto slash = result.find_last_of('/');
  result.insert(slash == std::string::npos ? 0 : slash + 1, 1, '.');
  result += ".position";
  return result;
}

InteractiveBookActivity::ReadingPosition InteractiveBookActivity::positionOf(const Cursor& cursor) {
  return {static_cast<uint32_t>(cursor.offset), static_cast<uint32_t>(cursor.text.offset)};
}

void InteractiveBookActivity::loadReadingPosition() {
  HalFile source;
  if (!Storage.openFileForRead("PRG", path.c_str(), source) || source.size() > std::numeric_limits<uint32_t>::max()) {
    return;
  }
  sourceSize = static_cast<uint32_t>(source.size());
  sourceModified = source.modificationTime();
  source.close();

  std::array<uint32_t, 6> data{};
  const auto positionPath = readingPositionPath();
  {
    auto saved = Storage.open(positionPath.c_str());
    if (!saved || saved.isDirectory() || saved.size() != sizeof(data) ||
        saved.read(data.data(), sizeof(data)) != static_cast<int>(sizeof(data))) return;
  }
  const auto [version, size, modified, type, offset, textOffset] = data;
  if (version != READING_POSITION_VERSION || size != sourceSize || modified != sourceModified ||
      type != static_cast<uint32_t>(contentType) || offset >= sourceSize || textOffset >= sourceSize - offset) {
    return;
  }
  savedPosition = {offset, textOffset};
  displayedPosition = savedPosition;

  // Rebuild the layout cursor so font or orientation changes still resume at the saved text.
  while (positionOf(cursor) < savedPosition) {
    Page candidate;
    if (!layoutPage(cursor, false, candidate) || !candidate.next) break;
    const auto nextPosition = positionOf(*candidate.next);
    if (nextPosition <= positionOf(cursor) || nextPosition > savedPosition) break;
    cursor = *candidate.next;
  }
}

void InteractiveBookActivity::saveReadingPosition() {
  if (sourceSize == 0 || displayedPosition == savedPosition) return;
  HalFile source;
  if (!Storage.openFileForRead("PRG", path.c_str(), source) || source.size() != sourceSize ||
      source.modificationTime() != sourceModified) return;
  source.close();

  const std::array data{READING_POSITION_VERSION, sourceSize, sourceModified, static_cast<uint32_t>(contentType),
                        displayedPosition.offset, displayedPosition.textOffset};
  if (ProgressFile::writeAtomicAt(readingPositionPath(), reinterpret_cast<const uint8_t*>(data.data()), sizeof(data))) {
    savedPosition = displayedPosition;
  }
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
  if (!Storage.openFileForRead("InteractiveBook", path.c_str(), file) || !file.seekSet(start.offset)) {
    return false;
  }
  const size_t fileSize = file.size();
  const auto area = UITheme::getInstance().getScreenSafeArea(renderer, !BaseTheme::buttonHintsHidden());
  const int x = area.x + MARGIN;
  const int width = area.width - 2 * MARGIN;
  const int top = area.y + MARGIN;
  const int bottom = area.y + area.height - MARGIN;
  const int fontId = SETTINGS.getStudyContentFontId();
  const int rowHeight = studyLineHeight(renderer, fontId);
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
  String row;
  auto fence = start.fence;
  bool afterListItem = start.afterListItem;
  bool indentedCode = start.indentedCode;
  const int codeIndent = std::min(width / 4, rowHeight / 2);
  const auto codeStyle = EpdFontFamily::REGULAR;

  while (file.position() < fileSize) {
    const size_t offset = file.position();
    const bool cached = loadedParagraph && loadedParagraph->offset == offset && loadedParagraph->nextOffset <= fileSize;
    if (cached) {
      if (!file.seekSet(loadedParagraph->nextOffset)) return false;
      text = {line.data(), loadedParagraph->length};
    } else {
      loadedParagraph.reset();
      if (readLine(file, line, text) != LineStatus::Ok) return false;
    }
    const bool blank = text.find_first_not_of(" \t") == text.npos;
    if (contentType == Content::Chapter && updateCodeFence(text, fence)) {
      afterListItem = indentedCode = false;
      continue;
    }
    const auto prefix = codeIndentPrefix(text);
    const bool listContinuation =
        afterListItem && prefix != 0 && studyBlock(text).kind == StudyBlockKind::ListItem;
    indentedCode = contentType == Content::Chapter && fence.length == 0 &&
                   ((prefix != 0 && !listContinuation) || (blank && indentedCode));
    if (indentedCode || fence.length != 0) {
      afterListItem = false;
      if (fence.length != 0) {
        const auto spaces = std::min(text.size(), text.find_first_not_of(' '));
        text.remove_prefix(std::min(spaces, static_cast<size_t>(fence.indent)));
      } else {
        text.remove_prefix(prefix);
      }
      auto consumed = offset == start.offset ? start.text : StudyTextCursor{};
      consumed.mode = StudyTextMode::Code;
      do {
        if (y + rowHeight > bottom) {
          result.next = Cursor{offset, consumed, fence, false, indentedCode};
          return true;
        }
        if (!text.empty()) {
          const auto rowStart = consumed;
          StudyTextRow layout;
          if (!wrapStudyRow(renderer, text, fontId, width - codeIndent, codeStyle, consumed, row, layout)) return false;
          if (draw) {
            clearBeforeDraw();
            if (!drawStudyRow(renderer, text, fontId, x + codeIndent, y, codeStyle, rowStart, row, layout)) return false;
          }
        }
        y += rowHeight;
      } while (consumed.offset < text.size());
      continue;
    }
    if (!cached && !removeStudyComments(file, line, text)) return false;
    if (text.find_first_not_of(" \t") == text.npos) continue;
    if (text.starts_with("<cp-section ") || text == "</cp-section>") {
      afterListItem = false;
      continue;
    }
    if (text == "<cp-pagebreak />") {
      if (y == top) continue;
      if (file.position() < fileSize) result.next = Cursor{file.position(), {}};
      return true;
    }
    const bool card = text.starts_with("<cp-card ");
    const bool quiz = text.starts_with("<cp-quiz ");
    if ((contentType == Content::Quiz && !quiz) || (contentType == Content::Flashcards && !card)) return false;
    if (card || quiz) {
      if (y != top) {
        result.next = Cursor{offset, {}};
        return true;
      }
      const auto end = card ? "</cp-card>" : "</cp-quiz>";
      while (true) {
        if (readLine(file, line, text) != LineStatus::Ok) return false;
        if (!removeStudyComments(file, line, text)) return false;
        if (text == end) break;
      }
      while (file.position() < fileSize) {
        const auto nextOffset = file.position();
        if (contentType == Content::Flashcards) {
          if (readLine(file, line, text) != LineStatus::Ok || !removeStudyComments(file, line, text)) return false;
          if (text.find_first_not_of(" \t") == text.npos) continue;
        }
        result.next = Cursor{nextOffset, {}};
        break;
      }
      result.interaction = offset;
      return true;
    }
    const auto image = imageReference(text);
    if (!image.path.empty()) {
      afterListItem = false;
      const auto imagePath = root + std::string(image.path);
      JpegToFramebufferConverter decoder;
      ImageDimensions dimensions;
      const int fallbackHeight = studyLineHeight(renderer, UI_12_FONT_ID, StudyTextMode::Literal);
      const auto drawFallback = [&] {
        const auto label = image.alt.empty() ? std::string_view(tr(STR_FLASHCARD_IMAGE_ERROR)) : image.alt;
        StudyTextCursor consumed;
        consumed.mode = StudyTextMode::Literal;
        const auto rowStart = consumed;
        StudyTextRow layout;
        return wrapStudyRow(renderer, label, UI_12_FONT_ID, width, EpdFontFamily::REGULAR, consumed, row, layout) &&
               drawStudyRow(renderer, label, UI_12_FONT_ID, x, y, EpdFontFamily::REGULAR, rowStart, row, layout);
      };
      if (!decoder.getDimensions(imagePath, dimensions) || dimensions.width <= 0 || dimensions.height <= 0) {
        if (y + fallbackHeight > bottom) {
          result.next = Cursor{offset, {}};
          return true;
        }
        if (draw) {
          clearBeforeDraw();
          if (!drawFallback()) return false;
        }
        y += fallbackHeight;
        continue;
      }
      const float scale = std::min({1.0f, static_cast<float>(width) / dimensions.width,
                                    static_cast<float>(bottom - top) / dimensions.height});
      const int w = std::max(1, static_cast<int>(scale * dimensions.width));
      const int h = std::max(1, static_cast<int>(scale * dimensions.height));
      const int imageHeight = std::max(h, fallbackHeight);
      if (y + imageHeight > bottom) {
        result.next = Cursor{offset, {}};
        return true;
      }
      if (draw) {
        clearBeforeDraw();
        RenderConfig config{x + (width - w) / 2, y, w, h};
        config.useExactDimensions = true;
        if (!decoder.decodeToFramebuffer(imagePath, renderer, config)) {
          renderer.fillRect(config.x, config.y, w, h, false);
          if (!drawFallback()) return false;
        }
      }
      y += imageHeight;
      continue;
    }
    const auto headingLevel = studyHeadingLevel(text);
    const auto style = headingLevel != 0 ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const auto block = studyBlock(text);
    afterListItem = block.kind == StudyBlockKind::ListItem;
    if (block.kind == StudyBlockKind::Rule) {
      if (y + rowHeight > bottom) {
        result.next = Cursor{offset, {}};
        return true;
      }
      if (draw) {
        clearBeforeDraw();
        renderer.drawLine(x, y + rowHeight / 2, x + width - 1, y + rowHeight / 2);
      }
      y += rowHeight;
      continue;
    }
    const bool listItem = block.kind == StudyBlockKind::ListItem;
    const bool quote = block.kind == StudyBlockKind::Quote;
    if (!cached && block.kind == StudyBlockKind::Text && !startsStudyBlock(text)) {
      if (y + rowHeight > bottom) {
        result.next = Cursor{offset, {}};
        return true;
      }
      if (!readStudyParagraph(file, line, text)) return false;
      loadedParagraph = Paragraph{offset, file.position(), text.size()};
    }
    const int indentStep = std::max(1, rowHeight / 2);
    char marker[11] = {};
    int markerSpace = 0;
    if (listItem) {
      text.copy(marker, block.markerLength, block.markerOffset);
      markerSpace = renderer.getTextWidth(fontId, marker) + std::max(1, indentStep / 2);
    }
    const bool hangingMarker = listItem && markerSpace < width;
    const auto contentOffset = listItem && !hangingMarker ? block.markerOffset : block.contentOffset;
    const auto content = text.substr(headingLevel != 0 ? headingLevel + 1 : contentOffset);
    if (!hangingMarker) markerSpace = 0;
    const int maxIndent = std::min(width / 3, width - markerSpace - 1);
    const auto depth = std::min(block.depth, static_cast<size_t>(maxIndent / indentStep));
    const int indent = static_cast<int>(depth) * indentStep;
    const int contentX = x + indent + markerSpace;
    const int contentWidth = width - indent - markerSpace;
    auto consumed = offset == start.offset ? start.text : StudyTextCursor{};
    if (headingLevel != 0 && y != top && consumed.offset == 0 && !content.empty()) {
      y += rowHeight / (headingLevel <= 2 ? 2 : 4);
    }
    const bool emptyBlock = content.empty() && (quote || listItem);
    do {
      if (consumed.offset == content.size() && !emptyBlock) break;
      if (y + rowHeight > bottom) {
        result.next = Cursor{offset, consumed, {}, afterListItem};
        return true;
      }
      const auto rowStart = consumed;
      StudyTextRow layout;
      if (!emptyBlock && !wrapStudyRow(renderer, content, fontId, contentWidth, style, consumed, row, layout)) {
        return false;
      }
      if (draw) {
        clearBeforeDraw();
        if (hangingMarker && rowStart.offset == 0) {
          const int markerY = y + studyAscender(renderer, fontId, rowStart.mode) - renderer.getFontAscenderSize(fontId);
          renderer.drawText(fontId, x + indent, markerY, marker);
        }
        if (quote) {
          for (size_t level = 0; level < depth; ++level) {
            const int barX = x + static_cast<int>(level) * indentStep;
            renderer.drawLine(barX, y, barX, y + rowHeight - 1);
          }
        }
        if (!emptyBlock && !drawStudyRow(renderer, content, fontId, contentX, y, style, rowStart, row, layout)) {
          return false;
        }
      }
      y += rowHeight;
    } while (consumed.offset < content.size());
    if (!quote) y = std::min(bottom, y + 4);
  }
  if (contentType == Content::Flashcards) return false;
  if (draw) clearBeforeDraw();
  return true;
}

bool InteractiveBookActivity::hasPreviousPage() const {
  return cursor.offset != 0 || cursor.text.offset != 0;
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
    while (previous.offset < cursor.offset ||
           (previous.offset == cursor.offset && previous.text.offset < cursor.text.offset)) {
      Page candidate;
      if (!layoutPage(previous, false, candidate) || !candidate.next) return false;
      const auto next = *candidate.next;
      if (next.offset == cursor.offset && next.text.offset == cursor.text.offset) {
        cursor = previous;
        break;
      }
      if (next.offset > cursor.offset || (next.offset == cursor.offset && next.text.offset > cursor.text.offset)) {
        return false;
      }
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
  // Opening a card overwrites the buffer used by the last paragraph.
  RenderLock lock(*this);
  loadedParagraph.reset();
  auto child = readInteraction(renderer, mappedInput, root, path.c_str(), chapterKey, line, offset, hasPreviousPage(),
                               page.next.has_value(), FlashcardActivity::Mode::Browse, &browseProgress);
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

namespace {
bool updateBrowseProgress(HalFile& file, InteractiveMarkdownLine& line, const size_t offset, const bool quiz,
                          StudyBrowseProgress& progress) {
  const size_t fileSize = file.size();
  if (progress.fileSize != fileSize || progress.quiz != quiz) progress = {};
  if (progress.total != 0 && progress.offset == offset) return true;

  // A forward move can resume at the last question or card tag.
  const bool resume = progress.total != 0 && progress.offset < offset;
  size_t scanned = resume ? progress.position - 1 : 0;
  if (!file.seekSet(resume ? progress.offset : 0)) return false;
  StudyCodeFence fence;
  std::string_view endTag;
  std::string_view text;
  size_t position = 0;
  while (true) {
    const size_t lineOffset = file.position();
    const auto status = readLine(file, line, text);
    if (status == LineStatus::End) {
      if (!endTag.empty() || position == 0) return false;
      progress = {fileSize, offset, position, scanned, quiz};
      return true;
    }
    if (status != LineStatus::Ok) return false;
    if (endTag.empty() && (updateCodeFence(text, fence) || fence.length != 0 || codeIndentPrefix(text) != 0)) continue;
    if (!removeStudyComments(file, line, text)) return false;
    if (!endTag.empty()) {
      if (text == endTag) endTag = {};
      continue;
    }
    const bool isCard = text.starts_with("<cp-card ");
    const bool isQuiz = text.starts_with("<cp-quiz ");
    if (!isCard && !isQuiz) continue;
    endTag = isQuiz ? "</cp-quiz>" : "</cp-card>";
    if (isQuiz != quiz) continue;
    ++scanned;
    if (lineOffset == offset) {
      position = scanned;
      if (progress.total != 0 && position <= progress.total) {
        progress.offset = offset;
        progress.position = position;
        return true;
      }
    }
  }
}

std::unique_ptr<Activity> readInteraction(GfxRenderer& renderer, MappedInputManager& input, const std::string& root,
                                          const char* path, const std::string& chapterKey,
                                          InteractiveMarkdownLine& line, const size_t offset, const bool previous,
                                          const bool next, const FlashcardActivity::Mode mode,
                                          StudyBrowseProgress* browseProgress,
                                          const lessonProgress::Card studyCard, const lessonProgress::StudyDay day,
                                          const lessonProgress::DailyUse dailyUse,
                                          const FlashcardActivity::Counts counts,
                                          FlashcardActivity::TestQuestion* testQuestion) {
  HalFile file;
  std::string_view text;
  if (!Storage.openFileForRead("InteractiveBook", path, file) || !file.seekSet(offset) ||
      readLine(file, line, text) != LineStatus::Ok || !removeStudyComments(file, line, text)) return {};
  const bool quiz = text.starts_with("<cp-quiz ");
  if (testQuestion && !quiz) return {};
  if (!quiz && !text.starts_with("<cp-card ")) return {};
  const auto id = attribute(text, "id");
  if (!validId(id)) return {};
  std::string ratingKey;
  if (!testQuestion) ratingKey = chapterKey + "/" + std::string(id);
  auto card = makeUniqueNoThrow<FlashcardActivity::Card>();
  if (!card) return {};
  if (quiz) {
    const auto answer = attribute(text, "answer");
    if (answer.size() != 1 || answer.front() < 'A' || answer.front() > 'D') return {};
    card->quiz.emplace();
    card->quiz->correct = static_cast<size_t>(answer.front() - 'A');
  } else {
    const auto ipa = attribute(text, "ipa");
    if (!ipa.empty() && !card->ipa.concat(ipa.data(), ipa.size())) return {};
    const auto pos = attribute(text, "pos");
    if (pos.size() <= 32 && !pos.empty() && !card->partOfSpeech.concat(pos.data(), pos.size())) return {};
  }
  const auto end = quiz ? "</cp-quiz>" : "</cp-card>";
  Block block = quiz ? Block::Front : Block::None;
  std::string_view closeTag;
  bool frontSeen = false;
  bool backSeen = false;
  bool frontExampleSeen = false;
  bool backExampleSeen = false;
  bool legacyExample = false;
  bool paragraphBreak = false;
  FlashcardActivity::Face* exampleFace = nullptr;
  using InsertKind = FlashcardActivity::Face::InsertKind;
  size_t choiceCount = 0;
  bool exampleBreak = false;
  while (true) {
    if (readLine(file, line, text) != LineStatus::Ok) return {};
    if (!removeStudyComments(file, line, text)) return {};
    if (text == end) break;
    const bool blank = text.find_first_not_of(" \t") == std::string_view::npos;
    if (exampleFace) {
      if (text == "</cp-example>") {
        exampleFace = nullptr;
      } else if (text.starts_with("<cp-") || text.starts_with("</cp-")) {
        return {};
      } else if (blank) {
        exampleBreak = !exampleFace->example.isEmpty();
      } else {
        if (exampleBreak && !exampleFace->example.concat('\n')) return {};
        if (!addText(exampleFace->example, text, !exampleBreak)) return {};
        exampleBreak = false;
      }
      continue;
    }
    if (blank) {
      paragraphBreak = true;
      continue;
    }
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
      if (quiz) return {};
      const bool front = block == Block::Front;
      bool& seen = front ? frontExampleSeen : backExampleSeen;
      if (seen) return {};
      seen = true;
      exampleFace = front ? &card->front : &card->back;
      exampleBreak = false;
      if (block == Block::None) {
        legacyExample = true;
      } else if (!exampleFace->addInsert(InsertKind::Example)) {
        return {};
      }
    } else if (text == closeTag) {
      block = Block::None;
      closeTag = {};
    } else if (text.starts_with("<cp-") || text.starts_with("</cp-")) {
      return {};
    } else if (quiz && block == Block::Front && text.size() > 5 && text.starts_with("- ") &&
               text[3] == '.' && text[4] == ' ') {
      if (choiceCount >= card->quiz->choices.size() || text[2] != 'A' + static_cast<int>(choiceCount)) return {};
      auto& choice = card->quiz->choices[choiceCount++];
      if (!choice.concat(text.data() + 2, 3) || !addText(choice, text.substr(5), false) ||
          std::string_view(choice.c_str() + 3).find_first_not_of(" \t") == std::string_view::npos) return {};
    } else if (block == Block::Front || block == Block::Back) {
      auto& face = block == Block::Front ? card->front : card->back;
      const auto image = imageReference(text);
      if (image.path.empty()) {
        if (text.starts_with("![")) return {};
        const size_t start = face.insertCount == 0 ? 0 : face.inserts[face.insertCount - 1].offset;
        if ((face.text.length() > start && !face.text.concat(paragraphBreak ? '\n' : ' ')) ||
            !addText(face.text, text, false)) {
          return {};
        }
        paragraphBreak = false;
      } else {
        if (!face.image.isEmpty() || !face.image.concat(image.path.data(), image.path.size())) return {};
        const auto altSize = image.alt.size() > MAX_CARD_IMAGE_ALT_BYTES
                                 ? utf8SafeTruncateBuffer(image.alt.data(), MAX_CARD_IMAGE_ALT_BYTES)
                                 : image.alt.size();
        if (altSize != 0 && !face.imageAlt.concat(image.alt.data(), altSize)) return {};
        if (!quiz && !face.addInsert(InsertKind::Image)) return {};
      }
    } else {
      return {};
    }
  }
  if (exampleFace || !closeTag.empty() || (quiz && choiceCount != card->quiz->choices.size())) return {};
  if (legacyExample && !card->back.addInsert(InsertKind::LegacyExample)) return {};
  if (!card->front.hasContent() || (!quiz && (!frontSeen || !backSeen || !card->back.hasContent()))) return {};
  card->counts = counts;
  if (browseProgress && updateBrowseProgress(file, line, offset, quiz, *browseProgress)) {
    card->browsePosition = browseProgress->position;
    card->browseTotal = browseProgress->total;
  }
  file.close();
  return makeUniqueNoThrow<FlashcardActivity>(renderer, input, root, std::move(card), std::move(ratingKey), previous,
                                             next, mode, studyCard, day, dailyUse, testQuestion);
}
}  // namespace

void InteractiveBookActivity::render(RenderLock&&) {
  page = {};
  if (!layoutPage(cursor, true, page) || interactionFailed) {
    renderer.clearScreen();
    renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, tr(STR_ERROR_GENERAL_FAILURE));
  } else {
    displayedPosition = positionOf(cursor);
    // The input loop opens the card. Skip refreshing the intermediate page.
    if (page.interaction) return;
  }
  GUI.drawButtonHints(renderer, tr(STR_BACK), "", hasPreviousPage() ? tr(STR_FLASHCARD_PREV_KEY) : "",
                      page.next ? tr(STR_FLASHCARD_NEXT_KEY) : "");
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
