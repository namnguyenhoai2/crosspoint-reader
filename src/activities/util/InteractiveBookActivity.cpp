#include "InteractiveBookActivity.h"

#include <Arduino.h>
#include <BoardConfig.h>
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
#include "StudyText.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/IntervalSelectionActivity.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/icons/customListIcons.h"
#include "fontIds.h"

namespace {
constexpr std::string_view BOOK_HEADER = "<!-- crosspoint-book version=1 id=";
constexpr unsigned long HOLD_MS = 450;
constexpr int MARGIN = 16;
constexpr int MAX_CARD_IMAGE_ALT_BYTES = 256;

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

std::string_view readBookId(HalFile& file, char* buffer, const size_t capacity, bool* flashcards = nullptr) {
  std::string_view text;
  if (readLine(file, buffer, capacity, text) != LineStatus::Ok) return {};
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  if (!text.starts_with(BOOK_HEADER) || !text.ends_with(" -->")) return {};
  const auto header = text.substr(BOOK_HEADER.size(), text.size() - BOOK_HEADER.size() - 4);
  const auto separator = header.find(' ');
  const auto id = header.substr(0, separator);
  if (separator != std::string_view::npos) {
    const auto kind = header.substr(separator + 1);
    if (!kind.starts_with("kind=") || !validId(kind.substr(5))) return {};
    if (flashcards) *flashcards = kind == "kind=flashcards";
  }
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
                                          lessonProgress::Card studyCard = lessonProgress::Card::Review,
                                          lessonProgress::StudyDay day = {},
                                          lessonProgress::DailyUse dailyUse = lessonProgress::DailyUse::None,
                                          FlashcardActivity::Counts counts = {});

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
      rows[0].label = tr(STR_INTERACTIVE_BOOK_READ_CHAPTER);
      rows[0].icon = freeink::ui::bitmapFromIcon(icon_book_open_24);
      rows[0].actionValue = 0;
      int next = 1;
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

  int listCount() const override { return 1 + !cards.isEmpty() + !quiz.isEmpty(); }
  const char* headerTitle() const override { return title.c_str(); }

  void buildScreen(UiScreen& screen) override {
    screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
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
    const bool openCards = index == 1 && !cards.isEmpty();
    const auto mode = index == 0 ? Content::Chapter : (openCards ? Content::Flashcards : Content::Quiz);
    auto path = bookPath(root, index == 0 ? source : (openCards ? cards : quiz));
    if (path.isEmpty()) return;
    auto child = makeUniqueNoThrow<InteractiveBookActivity>(renderer, mappedInput, root, std::move(path), chapterKey,
                                                           mode);
    if (!child) return;
    app.clearTapFlash();
    startActivityForResult(std::move(child), [](const ActivityResult&) {});
  }
};

class StudyLimitSettingsActivity final : public UiListActivity {
 public:
  StudyLimitSettingsActivity(GfxRenderer& renderer, MappedInputManager& input, std::string filename)
      : UiListActivity("StudyLimitSettings", renderer, input), filename(std::move(filename)) {}

  void onEnter() override {
    auto file = Storage.open(filename.c_str());
    bool failed = false;
    if (file && !file.isDirectory()) reader = makeUniqueNoThrow<lessonProgress::Reader>(std::move(file));
    if (!reader) failed = !!file || Storage.exists(filename.c_str());
    RenderLock lock(*this);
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
  static constexpr std::array LABELS = {StrId::STR_STUDY_DECK_NEW_LIMIT, StrId::STR_STUDY_DECK_REVIEW_LIMIT};
  static_assert(LABELS.size() == static_cast<size_t>(Field::Count));
  const std::string filename;
  lessonProgress::LimitOverrides overrides;
  std::unique_ptr<lessonProgress::Reader> reader;
  std::array<std::array<char, 6>, LABELS.size()> values{};
  StrId status = StrId::STR_STUDY_LIMITS;
  bool loaded = false;

  int listCount() const override { return loaded ? static_cast<int>(LABELS.size()) + 1 : 0; }
  const char* headerTitle() const override { return I18N.get(status); }

  void buildScreen(UiScreen& screen) override {
    screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
    if (!loaded) return;
    auto props = makeListProps();
    props.rowProviderCtx = this;
    props.rowProvider = [](void* context, uint16_t index, freeink::ui::ListItem& item) {
      auto& self = *static_cast<StudyLimitSettingsActivity*>(context);
      item.actionValue = static_cast<int16_t>(index);
      if (index == LABELS.size()) {
        item.label = tr(STR_STUDY_RESET_PROGRESS);
        return;
      }
      item.label = I18N.get(LABELS[index]);
      const auto value = self.overrides.get(static_cast<Field>(index));
      if (value == lessonProgress::INHERIT_LIMIT) {
        item.value = tr(STR_STUDY_INHERIT_LIMIT);
      } else {
        auto& text = self.values[index];
        std::snprintf(text.data(), text.size(), "%u", static_cast<unsigned>(value));
        item.value = text.data();
      }
    };
    props.count = static_cast<uint16_t>(listCount());
    props.action = ACTION_ROW;
    syncListViewport(screen, props);
    screen.list(props);
  }

  void activateIndex(const int index) override {
    if (index < 0 || index >= listCount()) return;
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
    const auto& defaults = SETTINGS.studyDailyLimits;
    const auto defaultLimit = field == Field::DeckNew ? defaults.newCards : defaults.reviews;
    const uint16_t initialValue = current == lessonProgress::INHERIT_LIMIT ? defaultLimit : current;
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
  explicit ReviewActivity(InteractiveBookIndexActivity& book)
      : Activity("FlashcardReview", book.renderer, book.mappedInput), book(book) {}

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
        screen = sessionOnly && count != 0 ? Screen::ClockWarning : Screen::Overview;
      }
    }
    requestUpdate();
  }

  void loop() override {
    using Button = MappedInputManager::Button;
    if (mappedInput.wasBackGesture() || mappedInput.wasLongPressed(Button::Up, HOLD_MS)) {
      finish();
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
      const int button = mappedInput.getReleasedFrontButtonPosition();
      if (button == 0) {
        finish();
      } else if (button == 1 && canBrowse()) {
        setResult(ActivityResult{MenuResult{BROWSE_ACTION}});
        finish();
      } else if (button == 2 && (screen == Screen::Overview || screen == Screen::ClockWarning)) {
        setResult(ActivityResult{MenuResult{SETTINGS_ACTION}});
        finish();
      } else if (button == 3 || mappedInput.wasReleased(Button::Confirm)) {
        RenderLock lock(*this);
        const auto time = sessionOnly ? 0 : lessonProgress::now();
        switch (screen) {
          case Screen::Overview:
            if (canAddNewFromOverview()) {
              addNew(time);
              break;
            }
            [[fallthrough]];
          case Screen::ClockWarning:
          case Screen::Retry:
            for (size_t i = 0; i < count; ++i) cards[i].skipped = false;
            position = 0;
            selectNext(time);
            break;
          case Screen::Waiting:
          case Screen::Empty:
          case Screen::Complete:
            if (canAddNew()) addNew(time);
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
    const auto path = bookPath(book.root, chapter.reviewSource());
    auto child = path.isEmpty()
                     ? nullptr
                     : readInteraction(renderer, mappedInput, book.root, path.c_str(), book.bookId + "/" + chapter.id,
                                       line, entry.offset, position > 0, true, mode, studyCard(entry.state), day,
                                       dailyUse(entry), cardCounts());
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
        finish();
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
    const char* continueHint = "";
    switch (screen) {
      case Screen::Cards:
        return;
      case Screen::ClockWarning:
        message = tr(STR_STUDY_SESSION_ONLY);
        continueHint = tr(STR_STUDY_LEARN);
        break;
      case Screen::Overview:
        continueHint = canAddNewFromOverview() ? tr(STR_STUDY_LEARN_MORE) : tr(STR_STUDY_LEARN);
        break;
      case Screen::Retry:
        message = tr(STR_STUDY_REVIEW_REMAINING);
        continueHint = tr(STR_RETRY);
        break;
      case Screen::Empty:
        if (reviewLimitReached()) {
          message = tr(STR_STUDY_REVIEW_LIMIT_REACHED);
        } else {
          message = canAddNew() ? tr(STR_STUDY_NEW_LIMIT_REACHED) : tr(STR_STUDY_LEARN_EMPTY);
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
    if ((screen == Screen::Waiting || screen == Screen::Empty || screen == Screen::Complete) && canAddNew()) {
      continueHint = tr(STR_STUDY_LEARN_MORE);
    }
    renderer.clearScreen();
    if (screen == Screen::Overview) {
      drawStudyOverview();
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
      char summary[80];
      if (sessionOnly) {
        std::snprintf(summary, sizeof(summary), tr(STR_STUDY_LEARN_PRACTICED_FORMAT), reviewed + learned);
        renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, summary);
      } else {
        const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
        std::snprintf(summary, sizeof(summary), tr(STR_STUDY_LEARN_REVIEWED_FORMAT), reviewed);
        renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, summary);
        std::snprintf(summary, sizeof(summary), tr(STR_STUDY_LEARN_NEW_FORMAT), learned);
        renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN + lineHeight, summary);
        if (reviewLimitReached()) {
          renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN + 2 * lineHeight, tr(STR_STUDY_REVIEW_LIMIT_REACHED));
        }
      }
    } else {
      renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, message);
    }
    const char* browseHint = canBrowse() ? tr(STR_STUDY_BROWSE_DECK) : "";
    const char* settingsHint =
        screen == Screen::Overview || screen == Screen::ClockWarning ? tr(STR_STUDY_LIMITS) : "";
    GUI.drawButtonHints(renderer, tr(STR_BACK), browseHint, settingsHint, continueHint);
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  }

 private:
  enum class Screen : uint8_t { Cards, ClockWarning, Overview, Retry, Waiting, Empty, Complete, DayChanged, Failed };
  enum class State : uint8_t { Learning, Relearning, Due, New, Future, Done };
  static constexpr unsigned EXTRA_NEW_CARDS = 5;
  struct Entry {
    int64_t dueAt = 0;
    uint32_t hash;
    size_t offset;
    uint16_t chapter;
    State state;
    uint8_t rating = 0;
    // Prev can return to a card already included in the session totals.
    bool counted = false;
    bool interday = false;
    bool skipped = false;
  };

  const InteractiveBookIndexActivity& book;
  std::unique_ptr<Entry[]> cards;
  size_t count = 0;
  size_t position = 0;
  unsigned reviewed = 0;
  unsigned learned = 0;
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
  lessonProgress::StudyDay day;
  int64_t nextLearningAt = 0;
  unsigned waitingCards = 0;
  unsigned waitMinutes = 0;
  unsigned long checkedAt = 0;
  Screen screen = Screen::Cards;
  bool sessionOnly = false;
  InteractiveMarkdownLine line;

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

  bool canAddNew() const {
    if (sessionOnly || seenNew < newLimit || seenNew >= newBudget) return false;
    for (size_t i = 0; i < count; ++i) {
      if (cards[i].state == State::New) return true;
    }
    return false;
  }

  bool canAddNewFromOverview() const {
    return dueToday == 0 && learningToday == 0 && canAddNew();
  }

  void addNew(const int64_t time) {
    if (time != 0 && !day.contains(time)) {
      screen = Screen::DayChanged;
      return;
    }
    if (!lessonProgress::appendGrant(lessonProgress::path(book.root, book.bookId), time, EXTRA_NEW_CARDS)) {
      screen = Screen::Failed;
      return;
    }
    newLimit += EXTRA_NEW_CARDS;
    position = 0;
    selectNext(time);
  }

  bool canBrowse() const {
    return screen == Screen::Overview || screen == Screen::ClockWarning || screen == Screen::Failed;
  }

  void complete(Entry& card) {
    card.skipped = false;
    if (!card.counted) {
      if (card.state == State::New || card.state == State::Learning) {
        ++learned;
      } else {
        ++reviewed;
      }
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
    bool hasSkipped = false;
    for (size_t i = 0; i < count; ++i) {
      const auto& card = cards[i];
      if (card.skipped && available(card, time)) {
        hasSkipped = true;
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
    if (hasSkipped) {
      screen = Screen::Retry;
    } else if (nextLearningAt != 0) {
      screen = Screen::Waiting;
      waitMinutes = minutesUntilWaitingEnds(time);
    } else {
      screen = reviewed + learned == 0 ? Screen::Empty : Screen::Complete;
    }
  }

  // Count first so the exact-sized queue is the only allocation for deck entries.
  bool scanCards(Entry* output, const size_t capacity, size_t& found) {
    found = 0;
    for (size_t chapter = 0; chapter < book.count; ++chapter) {
      const auto& source = book.chapters[chapter];
      const auto prefix = book.bookId + "/" + source.id + "/";
      HalFile file;
      const auto path = bookPath(book.root, source.reviewSource());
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
        if (text.starts_with("<cp-quiz ")) {
          closeTag = "</cp-quiz>";
          continue;
        }
        if (!text.starts_with("<cp-card ")) continue;
        const auto id = attribute(text, "id");
        if (!validId(id)) return false;
        if (output) {
          if (found == capacity) return false;
          output[found] = {0, reviewKeyHash(prefix, id), offset, static_cast<uint16_t>(chapter), State::New};
        }
        ++found;
        closeTag = "</cp-card>";
      }
      if (!closeTag.empty()) return false;
    }
    return true;
  }

  void drawStudyOverview() const {
    const auto area = UITheme::getInstance().getScreenSafeArea(renderer, !BaseTheme::buttonHintsHidden());
    constexpr int font = UI_12_FONT_ID;
#ifdef OMIT_FONTS
    constexpr int numberFont = NOTOSANS_14_FONT_ID;
#else
    constexpr int numberFont = NOTOSANS_18_FONT_ID;
#endif
    const int line = renderer.getLineHeight(font);
    const int numberLine = renderer.getLineHeight(numberFont);
    const int x = area.x + MARGIN;
    const int width = area.width - 2 * MARGIN;
    const int bottom = area.y + area.height;
    if (width <= 0 || line <= 0 || numberLine <= 0) return;

    const int top = area.y + MARGIN;
    const int pad = std::clamp(width / 20, 8, 24);
    const int panelHeight = 2 * line + numberLine + 3 * pad;
    int panelY = top;
    char label[80];
    if (top + numberLine + line + panelHeight + pad + 14 <= bottom) {
      const auto title = renderer.truncatedText(numberFont, book.title.c_str(), width, EpdFontFamily::BOLD);
      renderer.drawText(numberFont, x, top, title.c_str(), true, EpdFontFamily::BOLD);
      std::snprintf(label, sizeof(label), tr(STR_STUDY_DECK_SIZE_FORMAT), static_cast<unsigned>(deckSize));
      renderer.drawText(font, x, top + numberLine, label);
      const int ruleY = top + numberLine + line + pad / 2;
      renderer.drawLine(x, ruleY, x + width - 1, ruleY);
      panelY += numberLine + line + pad + 8;
    }
    if (panelY + panelHeight + 8 > bottom) return;
    constexpr int step = 4;
    const int panelWidth = width - 2 * step;
    if (panelWidth < 3 * line) return;
    for (int layer = 2; layer >= 0; --layer) {
      const int offset = layer * step;
      renderer.fillRoundedRect(x + offset, panelY + offset, panelWidth, panelHeight, 14, Color::White);
      renderer.drawRoundedRect(x + offset, panelY + offset, panelWidth, panelHeight, 2, 14, true);
    }
    const char* today = tr(STR_STUDY_TODAY);
    const auto tab = renderer.truncatedText(font, today, panelWidth - 16, EpdFontFamily::BOLD);
    const int tabWidth = renderer.getTextWidth(font, tab.c_str(), EpdFontFamily::BOLD) + 16;
    renderer.fillRoundedRect(x, panelY, tabWidth, line + pad, 14, true, false, false, true, Color::Black);
    renderer.drawText(font, x + 8, panelY + pad / 2, tab.c_str(), false, EpdFontFamily::BOLD);
    const unsigned values[] = {newToday, learningToday, dueToday};
    const StrId names[] = {StrId::STR_STUDY_COLUMN_NEW, StrId::STR_STUDY_COLUMN_LEARNING, StrId::STR_STUDY_COLUMN_DUE};
    const int column = panelWidth / 3;
    for (int i = 0; i < 3; ++i) {
      const int center = x + i * column + column / 2;
      std::snprintf(label, sizeof(label), "%u", values[i]);
      const int valueWidth = renderer.getTextWidth(numberFont, label, EpdFontFamily::BOLD);
      if (valueWidth <= column) {
        renderer.drawText(numberFont, center - valueWidth / 2, panelY + line + 2 * pad, label, true, EpdFontFamily::BOLD);
      }
      const auto name = renderer.truncatedText(font, I18N.get(names[i]), column - 4);
      renderer.drawText(font, center - renderer.getTextWidth(font, name.c_str()) / 2,
                        panelY + line + 2 * pad + numberLine, name.c_str());
    }
    auto historyArea = area;
    const int summaryY = bottom - line - pad / 2;
    const int historyTop = panelY + panelHeight + 2 * step + 12;
    if (summaryY >= historyTop) {
      std::snprintf(label, sizeof(label), tr(STR_STUDY_READY_FORMAT), newToday + learningToday + dueToday);
      const auto summary = renderer.truncatedText(font, label, width, EpdFontFamily::BOLD);
      const int summaryWidth = renderer.getTextWidth(font, summary.c_str(), EpdFontFamily::BOLD);
      renderer.drawText(font, x + (width - summaryWidth) / 2, summaryY, summary.c_str(), true, EpdFontFamily::BOLD);
      historyArea.height = summaryY - area.y - pad / 2;
    }
    if (day.end > day.start) drawStudyHistory(historyArea, historyTop);
  }

  void drawStudyHistory(const Rect& area, const int top) const {
    const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
    if (lineHeight <= 0 || top + 2 * lineHeight > area.y + area.height) return;
    const int x = area.x + MARGIN;
    char todayLabel[80];
    std::snprintf(todayLabel, sizeof(todayLabel), tr(STR_STUDY_RATINGS_TODAY_FORMAT), ratingsByDay.back());
    unsigned streak = 0;
    size_t index = ratingsByDay.back() > 0 ? HISTORY_DAYS : HISTORY_DAYS - 1;
    while (index > 0 && ratingsByDay[--index] > 0) ++streak;
    const bool capped = streak == HISTORY_DAYS || (streak == HISTORY_DAYS - 1 && ratingsByDay.back() == 0);
    char streakLabel[80];
    std::snprintf(streakLabel, sizeof(streakLabel), tr(STR_STUDY_STREAK_FORMAT), streak, capped ? "+" : "");
    constexpr int gap = 4;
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
    const int width = area.width - 2 * MARGIN;
    const char* streakTitle = tr(STR_STUDY_CURRENT_STREAK);
    const char* ratingsTitle = tr(STR_STUDY_RATINGS_TODAY);
    char streakValue[32];
    std::snprintf(streakValue, sizeof(streakValue),
                  streak == 1 ? tr(STR_STUDY_ONE_DAY_FORMAT) : tr(STR_STUDY_DAYS_FORMAT), streak, capped ? "+" : "");
    char ratingsValue[16];
    std::snprintf(ratingsValue, sizeof(ratingsValue), "%u", ratingsByDay.back());
    const int statsWidth =
        std::max({renderer.getTextWidth(UI_12_FONT_ID, ratingsTitle), renderer.getTextWidth(UI_12_FONT_ID, streakTitle),
                  numberOffset + renderer.getTextWidth(numberFont, streakValue, EpdFontFamily::BOLD),
                  numberOffset + renderer.getTextWidth(numberFont, ratingsValue, EpdFontFamily::BOLD)});
    const StrId weekdays[] = {StrId::STR_STUDY_MON, StrId::STR_STUDY_TUE, StrId::STR_STUDY_WED, StrId::STR_STUDY_THU,
                              StrId::STR_STUDY_FRI, StrId::STR_STUDY_SAT, StrId::STR_STUDY_SUN};
    int dayLabelWidth = 0;
    for (const auto id : weekdays) {
      dayLabelWidth = std::max(dayLabelWidth, renderer.getTextWidth(UI_10_FONT_ID, I18N.get(id)));
    }
    const int gridX = x + dayLabelWidth + gap;
    const int gridWidth = width - dayLabelWidth - gap;
    const bool sideBySide = gridWidth >= weeks * (lineHeight + gap) + MARGIN + statsWidth;
    const int gridY = top + lineHeight + gap;
    const int gridBottom = area.y + area.height - (sideBySide ? 0 : 2 * lineHeight + gap);
    const int gridBudget = gridWidth - (sideBySide ? MARGIN + statsWidth : 0);
    const int cell = std::min({lineHeight + gap, (gridBudget + gap) / weeks - gap,
                               (gridBottom - gridY - 2 * lineHeight - lineHeight / 2 + gap) / rows - gap});
    if (cell < 5) {
      renderer.drawText(UI_12_FONT_ID, x, top, todayLabel);
      renderer.drawText(UI_12_FONT_ID, x, top + lineHeight, streakLabel);
      return;
    }
    const char* activity = tr(STR_STUDY_ACTIVITY_HEADING);
    renderer.drawText(UI_12_FONT_ID, x, top, activity, true, EpdFontFamily::BOLD);
    const char* period = tr(STR_STUDY_HISTORY_42_DAYS);
    const int periodWidth = renderer.getTextWidth(UI_10_FONT_ID, period);
    if (renderer.getTextWidth(UI_12_FONT_ID, activity, EpdFontFamily::BOLD) + gap + periodWidth <= width) {
      renderer.drawText(UI_10_FONT_ID, x + width - periodWidth, top, period);
    }
    const auto drawCell = [&](int left, int y, int size, int level, bool today) {
      const int border = today ? 2 : 1;
      renderer.drawRoundedRect(left, y, size, size, border, 2, true);
      const int inner = size - 2 * border;
      if (inner <= 0 || level == 0) return;
      if (level == 4) {
        renderer.fillRect(left + border, y + border, inner, inner);
        return;
      }
      constexpr int stripePeriod = 6;
      constexpr int stripeWidths[] = {1, 2, 4};
      const int stripeWidth = stripeWidths[level - 1];
      for (int row = 0; row < inner; ++row) {
        // Advance the phase one pixel per row to keep the bands diagonal.
        const int phase = row % stripePeriod;
        for (int stripe = phase - stripePeriod; stripe < inner; stripe += stripePeriod) {
          const int start = std::max(0, stripe);
          const int end = std::min(inner, stripe + stripeWidth);
          if (start < end) {
            renderer.fillRect(left + border + start, y + border + row, end - start, 1);
          }
        }
      }
    };
    for (int row = 0; row < rows; ++row) {
      const int labelY = gridY + row * (cell + gap) + (cell - renderer.getLineHeight(UI_10_FONT_ID)) / 2;
      renderer.drawText(UI_10_FONT_ID, x, labelY, I18N.get(weekdays[row]));
    }
    const auto start = static_cast<time_t>(day.start);
    tm local{};
    const int weekday = localtime_r(&start, &local) ? (local.tm_wday + 6) % 7 : 6;
    const size_t todayCell = HISTORY_DAYS - DAYS_PER_WEEK + weekday;
    const size_t historyOffset = HISTORY_DAYS - 1 - todayCell;
    for (size_t i = 0; i < HISTORY_DAYS; ++i) {
      const int col = i / DAYS_PER_WEEK;
      const int row = i % DAYS_PER_WEEK;
      const int left = gridX + col * (cell + gap);
      const int y = gridY + row * (cell + gap);
      if (i > todayCell) {
        drawCell(left, y, cell, 0, false);
        const int center = y + cell / 2;
        renderer.drawLine(left + cell / 3, center, left + cell - 1 - cell / 3, center);
        continue;
      }
      const auto ratings = ratingsByDay[i + historyOffset];
      const int level = ratings >= 31 ? 4 : ratings >= 16 ? 3 : ratings >= 6 ? 2 : ratings > 0 ? 1 : 0;
      drawCell(left, y, cell, level, i == todayCell);
    }
    const int legendY = gridY + rows * (cell + gap) + lineHeight / 2;
    const int legendWidth = area.x + area.width - MARGIN - gridX;
    const char* less = tr(STR_STUDY_HEATMAP_LESS);
    const char* more = tr(STR_STUDY_HEATMAP_MORE);
    const int lessWidth = renderer.getTextWidth(UI_10_FONT_ID, less);
    const int moreWidth = renderer.getTextWidth(UI_10_FONT_ID, more);
    constexpr int levels = 5;
    const int swatch = std::clamp((legendWidth - lessWidth - moreWidth - (levels + 1) * gap) / levels, 5,
                                  std::max(5, std::min(lineHeight - 2, cell)));
    const int swatchWidth = levels * (swatch + gap) - gap;
    if (lessWidth + moreWidth + swatchWidth + 2 * gap <= legendWidth) {
      renderer.drawText(UI_10_FONT_ID, gridX, legendY, less);
      for (int level = 0; level < levels; ++level) {
        drawCell(gridX + lessWidth + gap + level * (swatch + gap), legendY, swatch, level, false);
      }
      renderer.drawText(UI_10_FONT_ID, gridX + lessWidth + swatchWidth + 2 * gap, legendY, more);
    } else {
      for (int level = 0; level < levels; ++level) {
        drawCell(gridX + level * (cell + gap), legendY, swatch, level, false);
      }
    }
    if (!sideBySide || 2 * (numberLine + lineHeight + gap) > gridBottom - gridY) {
      const int statsX = sideBySide ? gridX + weeks * (cell + gap) + MARGIN : x;
      const int statsY = sideBySide ? gridY : legendY + lineHeight + gap;
      renderer.drawText(UI_12_FONT_ID, statsX, statsY, streakLabel);
      renderer.drawText(UI_12_FONT_ID, statsX, statsY + lineHeight, todayLabel);
      return;
    }

    const int statsX = gridX + weeks * (cell + gap) + MARGIN;
    const int streakY = gridY + gap;
    const int ratingsY = streakY + numberLine + lineHeight + gap;
    const auto drawStatIcon = [&](const freeink::Icon& icon, int y) {
      const int iconY = y + (numberLine - iconSize) / 2;
      const int stride = (icon.w + 7) / 8;
      for (int row = 0; row < iconSize; ++row) {
        const int sourceY = row * icon.h / iconSize;
        for (int col = 0; col < iconSize; ++col) {
          const int sourceX = col * icon.w / iconSize;
          if ((icon.bits[sourceY * stride + sourceX / 8] & (0x80 >> (sourceX % 8))) == 0) {
            renderer.drawPixel(statsX + col, iconY + row, true);
          }
        }
      }
    };
    drawStatIcon(icon_study_flame_24, streakY);
    drawStatIcon(icon_study_check_check_24, ratingsY);
    const int numberY = (numberLine - renderer.getLineHeight(numberFont)) / 2;
    renderer.drawText(numberFont, statsX + numberOffset, streakY + numberY, streakValue, true, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, statsX, streakY + numberLine, streakTitle);
    renderer.drawText(numberFont, statsX + numberOffset, ratingsY + numberY, ratingsValue, true, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, statsX, ratingsY + numberLine, ratingsTitle);
  }

  bool loadRatings(const int64_t currentTime) {
    const auto filename = lessonProgress::path(book.root, book.bookId);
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
    while (const auto record = reader.next(budget)) {
      const bool today = day.contains(record->ratedAt);
      if (record->extraNewCards != 0 || record->limit) {
        overrides.observe(*record, day);
        continue;
      }
      const auto firstSlash = record->key.find('/');
      if (firstSlash == std::string_view::npos || record->key.substr(0, firstSlash) != book.bookId) continue;
      if (record->ratedAt >= dayStarts.front() && record->ratedAt <= currentTime) {
        const auto end = std::upper_bound(dayStarts.begin(), dayStarts.end(), record->ratedAt);
        ++ratingsByDay[end - dayStarts.begin() - 1];
      }
      if (today) countDailyUse(record->dailyUse);
      if (unmatched == 0) continue;
      const auto secondSlash = record->key.find('/', firstSlash + 1);
      if (secondSlash == std::string_view::npos) continue;
      const auto chapterId = record->key.substr(firstSlash + 1, secondSlash - firstSlash - 1);
      const auto cardId = record->key.substr(secondSlash + 1);
      const auto hash = reviewKeyHash(record->key);
      const auto first = std::lower_bound(cards.get(), cards.get() + count, hash,
                                          [](const Entry& entry, uint32_t key) { return entry.hash < key; });
      for (auto entry = first; entry != cards.get() + count && entry->hash == hash; ++entry) {
        const auto& chapter = book.chapters[entry->chapter];
        if (chapterId != chapter.id || entry->state != State::New) continue;
        if (openChapter != entry->chapter) {
          if (source) source.close();
          const auto path = bookPath(book.root, chapter.reviewSource());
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
    if (!scanCards(nullptr, 0, capacity)) return false;
    deckSize = capacity;
    if (capacity == 0) return true;
    cards = makeUniqueNoThrow<Entry[]>(capacity);
    if (!cards || !scanCards(cards.get(), capacity, count) || count != capacity) return false;
    if (currentTime != 0) {
      std::sort(cards.get(), cards.get() + count, [](const Entry& a, const Entry& b) { return a.hash < b.hash; });
      if (!loadRatings(currentTime)) return false;
    }
    std::sort(cards.get(), cards.get() + count, [](const Entry& a, const Entry& b) {
      if (a.state != b.state) return a.state < b.state;
      if (a.state == State::Due && a.rating != b.rating) return a.rating < b.rating;
      if ((a.state == State::Learning || a.state == State::Relearning || a.state == State::Due) &&
          a.dueAt != b.dueAt) return a.dueAt < b.dueAt;
      if (a.chapter != b.chapter) return a.chapter < b.chapter;
      return a.offset < b.offset;
    });
    count = std::find_if(cards.get(), cards.get() + count,
                         [](const Entry& entry) { return entry.state == State::Future; }) -
            cards.get();
    unsigned unseen = 0;
    unsigned reviewCandidates = 0;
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
    // Reserve today's review slots before offering new cards.
    newBudget = seenNew + remainingReviews() - dueToday;
    const auto newCeiling = std::min(newLimit, newBudget);
    newToday = std::min(unseen, newCeiling - std::min(seenNew, newCeiling));
    return true;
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

bool InteractiveBookIndexActivity::readTitle(const std::string& path, String& title, bool& flashcards) {
  HalFile file = Storage.open(path.c_str());
  flashcards = false;
  char header[128];
  if (!file || file.isDirectory() || readBookId(file, header, sizeof(header), &flashcards).empty()) {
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

bool InteractiveBookIndexActivity::loadIndex() {
  HalFile file;
  if (!Storage.openFileForRead("InteractiveBook", indexPath, file)) return false;
  char header[128];
  bookId = readBookId(file, header, sizeof(header), &flashcards);
  if (bookId.empty()) return false;
  const size_t body = file.position();
  auto line = makeUniqueNoThrow<InteractiveMarkdownLine>();
  if (!line) return false;
  std::string_view text;
  size_t capacity = 0;
  // FreeInk list actions carry a signed 16-bit row index.
  const size_t maxChapters = static_cast<size_t>(std::numeric_limits<int16_t>::max()) + 1 - (flashcards ? 2 : 0);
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
    if (!validId(id) || label.empty() || !isMarkdownReference(source) || source == "index.md" ||
        (!quiz.empty() && (!isMarkdownReference(quiz) || quiz == "index.md" || quiz == source)) ||
        (!cards.empty() && (!isMarkdownReference(cards) || cards == "index.md" || cards == source || cards == quiz))) {
      return false;
    }
    for (size_t i = 0; i < count; ++i) {
      if (chapters[i].id == id) return false;
    }
    auto& chapter = chapters[count];
    chapter.id = id;
    if (!chapter.title.concat(label.data(), label.size()) || !chapter.source.concat(source.data(), source.size()) ||
        (!quiz.empty() && !chapter.quiz.concat(quiz.data(), quiz.size())) ||
        (!cards.empty() && !chapter.cards.concat(cards.data(), cards.size()))) return false;
    ++count;
  }
  return count == capacity;
}

void InteractiveBookIndexActivity::onEnter() {
  {
    RenderLock lock(*this);
    if (!loadIndex()) {
      count = 0;
      chapters.reset();
    }
  }
  UiListActivity::onEnter();
  if (count == 0) return;
  if (flashcards) {
    if (BoardConfig::hasHorizontalKeys() && !mappedInput.hasTouch()) activateIndex(0);
  } else if (count == 1) {
    activateIndex(0);
  }
}

int InteractiveBookIndexActivity::listCount() const {
  return static_cast<int>(count + (flashcards && count != 0 ? 2 : 0));
}

const char* InteractiveBookIndexActivity::headerTitle() const {
  return title.isEmpty() ? tr(STR_SELECT_CHAPTER) : title.c_str();
}

void InteractiveBookIndexActivity::buildScreen(UiScreen& screen) {
  screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
  if (count == 0) {
    screen.centeredText(tr(STR_ERROR_GENERAL_FAILURE), screen.theme().bodyText);
    return;
  }
  auto props = makeListProps();
  props.rowProviderCtx = this;
  props.rowProvider = [](void* context, uint16_t index, freeink::ui::ListItem& item) {
    const auto& self = *static_cast<const InteractiveBookIndexActivity*>(context);
    if (self.flashcards && index == 0) {
      item.label = tr(STR_STUDY_LEARN);
    } else if (self.flashcards && index == self.count + 1) {
      item.label = tr(STR_STUDY_LIMITS);
    } else if (self.flashcards && self.count == 1) {
      item.label = tr(STR_STUDY_BROWSE_DECK);
    } else {
      item.label = self.chapters[index - (self.flashcards ? 1 : 0)].title.c_str();
    }
    item.actionValue = static_cast<int16_t>(index);
  };
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  syncListViewport(screen, props);
  screen.list(props);
}

void InteractiveBookIndexActivity::openStudyLimits(const bool returnToOverview) {
  auto settings = makeUniqueNoThrow<StudyLimitSettingsActivity>(renderer, mappedInput, lessonProgress::path(root, bookId));
  if (!settings) return;
  app.clearTapFlash();
  startActivityForResult(std::move(settings), [this, returnToOverview](const ActivityResult&) {
    if (returnToOverview) activateIndex(0);
  });
}

void InteractiveBookIndexActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  if (flashcards && index == 0) {
    auto review = makeUniqueNoThrow<ReviewActivity>(*this);
    if (!review) return;
    app.clearTapFlash();
    startActivityForResult(std::move(review), [this](const ActivityResult& result) {
      const auto* menu = std::get_if<MenuResult>(&result.data);
      if (menu && menu->action == ReviewActivity::BROWSE_ACTION) {
        if (count == 1) activateIndex(1);
      } else if (menu && menu->action == ReviewActivity::SETTINGS_ACTION) {
        openStudyLimits(true);
      } else if (BoardConfig::hasHorizontalKeys() && !mappedInput.hasTouch()) {
        finish();
      }
    });
    return;
  }
  if (flashcards && index == listCount() - 1) {
    openStudyLimits(false);
    return;
  }
  const auto& chapter = chapters[index - (flashcards ? 1 : 0)];
  const std::string key = bookId + "/" + chapter.id;
  std::unique_ptr<Activity> child;
  if (chapter.quiz.isEmpty() && chapter.cards.isEmpty()) {
    auto path = bookPath(root, chapter.source);
    if (path.isEmpty()) return;
    child = makeUniqueNoThrow<InteractiveBookActivity>(renderer, mappedInput, root, std::move(path), key);
  } else {
    child = makeUniqueNoThrow<ChapterMenuActivity>(renderer, mappedInput, root, chapter.title, key, chapter.source,
                                                  chapter.cards, chapter.quiz);
  }
  if (!child) return;
  app.clearTapFlash();
  startActivityForResult(std::move(child), [this](const ActivityResult&) {
    if (!flashcards && count == 1) finish();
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
                               page.next.has_value(), FlashcardActivity::Mode::Browse);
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
std::unique_ptr<Activity> readInteraction(GfxRenderer& renderer, MappedInputManager& input, const std::string& root,
                                          const char* path, const std::string& chapterKey,
                                          InteractiveMarkdownLine& line, const size_t offset, const bool previous,
                                          const bool next, const FlashcardActivity::Mode mode,
                                          const lessonProgress::Card studyCard, const lessonProgress::StudyDay day,
                                          const lessonProgress::DailyUse dailyUse,
                                          const FlashcardActivity::Counts counts) {
  HalFile file;
  std::string_view text;
  if (!Storage.openFileForRead("InteractiveBook", path, file) || !file.seekSet(offset) ||
      readLine(file, line, text) != LineStatus::Ok || !removeStudyComments(file, line, text)) return {};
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
    if (blank && (!quiz || text.empty())) {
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
        if (quiz) {
          if (!addText(face.text, text)) return {};
        } else {
          const size_t start = face.insertCount == 0 ? 0 : face.inserts[face.insertCount - 1].offset;
          if ((face.text.length() > start && !face.text.concat(paragraphBreak ? '\n' : ' ')) ||
              !addText(face.text, text, false)) {
            return {};
          }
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
  file.close();
  if (exampleFace || !closeTag.empty() || (quiz && choiceCount != card->quiz->choices.size())) return {};
  if (legacyExample && !card->back.addInsert(InsertKind::LegacyExample)) return {};
  if (!card->front.hasContent() || (!quiz && (!frontSeen || !backSeen || !card->back.hasContent()))) return {};
  card->counts = counts;
  if (!quiz && mode == FlashcardActivity::Mode::Browse && file.seekSet(0)) {
    StudyCodeFence fence;
    std::string_view endTag;
    size_t position = 0;
    size_t total = 0;
    while (true) {
      const auto lineOffset = file.position();
      const auto status = readLine(file, line, text);
      if (status == LineStatus::End) {
        if (endTag.empty() && position != 0) {
          card->browsePosition = position;
          card->browseTotal = total;
        }
        break;
      }
      if (status != LineStatus::Ok) break;
      if (endTag.empty() && (updateCodeFence(text, fence) || fence.length != 0 || codeIndentPrefix(text) != 0)) continue;
      if (!removeStudyComments(file, line, text)) break;
      if (!endTag.empty()) {
        if (text == endTag) endTag = {};
      } else if (text.starts_with("<cp-card ")) {
        endTag = "</cp-card>";
        ++total;
        if (lineOffset == offset) position = total;
      } else if (text.starts_with("<cp-quiz ")) {
        endTag = "</cp-quiz>";
      }
    }
  }
  return makeUniqueNoThrow<FlashcardActivity>(renderer, input, root, std::move(card), ratingKey, previous, next, mode,
                                             studyCard, day, dailyUse);
}
}  // namespace

void InteractiveBookActivity::render(RenderLock&&) {
  page = {};
  if (!layoutPage(cursor, true, page) || interactionFailed) {
    renderer.clearScreen();
    renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, tr(STR_ERROR_GENERAL_FAILURE));
  } else if (page.interaction) {
    // The input loop opens the card. Skip refreshing the intermediate page.
    return;
  }
  GUI.drawButtonHints(renderer, tr(STR_BACK), "", hasPreviousPage() ? tr(STR_FLASHCARD_PREV_KEY) : "",
                      page.next ? tr(STR_FLASHCARD_NEXT_KEY) : "");
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
