#include "FlashcardActivity.h"

#include <Epub/converters/JpegToFramebufferConverter.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>

#include "CrossPointSettings.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr int MARGIN = 16;
constexpr int HINT_MARGIN = 8;
constexpr int TEXT_LINES = 4;
#ifdef OMIT_FONTS
constexpr int STUDY_HEADING_FONT = NOTOSANS_14_FONT_ID;
#else
constexpr int STUDY_HEADING_FONT = NOTOSANS_18_FONT_ID;
#endif
constexpr unsigned long HOLD_MS = 450;
constexpr std::array<const char*, 4> ANSWER_LABELS = {"A", "B", "C", "D"};
struct Rating {
  const char* token;
  StrId label;
};
constexpr std::array<Rating, 4> RATINGS = {{{"again", StrId::STR_FLASHCARD_AGAIN},
                                            {"hard", StrId::STR_FLASHCARD_HARD},
                                            {"good", StrId::STR_FLASHCARD_GOOD},
                                            {"easy", StrId::STR_FLASHCARD_EASY}}};
constexpr size_t RATING_LINE_BYTES = 96;

std::optional<size_t> parseRating(std::string_view line, std::string_view key) {
  if (line.ends_with('\r')) line.remove_suffix(1);
  const auto comma = line.find(',');
  if (comma == std::string_view::npos || line.substr(0, comma) != key) return std::nullopt;
  const auto token = line.substr(comma + 1);
  for (size_t i = 0; i < RATINGS.size(); ++i) {
    if (token == RATINGS[i].token) return i;
  }
  return std::nullopt;
}

Rect cardArea(GfxRenderer& renderer, const bool hasFrontKeys) {
  return UITheme::getInstance().getScreenSafeArea(renderer, hasFrontKeys && !BaseTheme::buttonHintsHidden());
}

bool isRelativeImagePath(std::string_view path) {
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
}  // namespace

struct FlashcardActivity::RatingSearch {
  explicit RatingSearch(HalFile input) : file(std::move(input)), end(file.size()) {}

  HalFile file;
  size_t end;
  char line[RATING_LINE_BYTES];
  size_t start = sizeof(line);
  bool terminated = false;
  bool overlong = false;
};

FlashcardActivity::FlashcardActivity(GfxRenderer& renderer, MappedInputManager& input, const std::string& path,
                                     std::unique_ptr<Card> card, std::string ratingKey, const bool lessonHasPrevious,
                                     const bool lessonHasNext)
    : Activity("Flashcard", renderer, input),
      bookPath(path),
      card(std::move(card)),
      ratingKey(std::move(ratingKey)),
      lessonHasPrevious(lessonHasPrevious),
      lessonHasNext(lessonHasNext) {}

FlashcardActivity::~FlashcardActivity() = default;

void FlashcardActivity::onEnter() {
  Activity::onEnter();
  if (!card->quiz) startRatingSearch();
  requestUpdate();
}

void FlashcardActivity::onExit() {
  ratingSearch.reset();
  Activity::onExit();
}

void FlashcardActivity::loop() {
  using Button = MappedInputManager::Button;
#if LOG_LEVEL >= 2
  if (mappedInput.wasPressed(Button::Up)) {
    LOG_DBG("FLASHCARD", "Up press, down=%d, hold threshold=%lu ms", mappedInput.isPressed(Button::Down), HOLD_MS);
  }
  if (mappedInput.wasPressed(Button::Down)) {
    LOG_DBG("FLASHCARD", "Down press, up=%d, hold threshold=%lu ms", mappedInput.isPressed(Button::Up), HOLD_MS);
  }
#endif

  if (mappedInput.wasLongPressed(Button::Up, HOLD_MS)) {
    LOG_DBG("FLASHCARD", "Up hold, held=%lu ms, action=exit", mappedInput.getHeldTime());
    finish();
  } else if (mappedInput.wasBackGesture()) {
    finish();
  } else if (mappedInput.wasLongPressed(Button::Down, HOLD_MS)) {
    LOG_DBG("FLASHCARD", "Down hold, held=%lu ms, action=flip", mappedInput.getHeldTime());
    flipCard();
  } else if (mappedInput.wasReleased(Button::Up)) {
    LOG_DBG("FLASHCARD", "Up release, held=%lu ms, action=previous", mappedInput.getHeldTime());
    moveCard(false);
  } else if (mappedInput.wasReleased(Button::Down)) {
    LOG_DBG("FLASHCARD", "Down release, held=%lu ms, action=next", mappedInput.getHeldTime());
    moveCard(true);
  } else {
    const int position = mappedInput.getReleasedFrontButtonPosition();
    if (position < 0) {
      advanceRatingSearch();
      return;
    }

    RenderLock lock(*this);
    if (canAnswer) {
      chosenAnswer = static_cast<size_t>(position);
      showingBack = true;
      canAnswer = false;
    } else if (canRate) {
      const auto rating = static_cast<size_t>(position);
      const bool searchWasPending = static_cast<bool>(ratingSearch);
      ratingSearch.reset();
      const bool saved = saveRating(rating);
      ratingStatus = saved ? RatingStatus::Saved : RatingStatus::WriteFailed;
      if (saved) {
        lastRating = rating;
        canRate = false;
      }
      lock.unlock();
      if (saved) {
        moveCard(true);
      } else if (searchWasPending) {
        startRatingSearch();
      }
      requestUpdate();
      return;
    } else if (navigationKeys != NavigationKeys::Hidden) {
      lock.unlock();
      switch (position) {
        case 0:
          finish();
          break;
        case 1:
          flipCard();
          break;
        case 2:
          moveCard(false);
          break;
        case 3:
          moveCard(true);
          break;
      }
      return;
    } else {
      return;
    }
    lock.unlock();
    requestUpdate();
  }
}

void FlashcardActivity::flipCard() {
  RenderLock lock(*this);
  chosenAnswer.reset();
  showingBack = !showingBack;
  canAnswer = false;
  navigationKeys = NavigationKeys::Hidden;
  canRate = false;
  lock.unlock();
  requestUpdate();
}

void FlashcardActivity::moveCard(const bool forward) {
  if (forward ? lessonHasNext : lessonHasPrevious) {
    setResult(ActivityResult{forward ? LessonTurn::Next : LessonTurn::Previous});
    finish();
  }
}

std::string FlashcardActivity::ratingLogPath() const {
  const auto directory = bookPath.substr(0, bookPath.find_last_of('/') + 1);
  return directory + "." + ratingKey.substr(0, ratingKey.find('/')) + ".lesson-progress-v1.csv";
}

void FlashcardActivity::startRatingSearch() {
  auto file = Storage.open(ratingLogPath().c_str());
  if (file && file.size() > 0) ratingSearch = makeUniqueNoThrow<RatingSearch>(std::move(file));
}

void FlashcardActivity::advanceRatingSearch() {
  if (!ratingSearch) return;
  auto& search = *ratingSearch;
  char chunk[128];
  std::optional<size_t> rating;
  const auto readLine = [&] {
    if (!search.terminated || search.overlong) return std::optional<size_t>{};
    return parseRating({search.line + search.start, sizeof(search.line) - search.start}, ratingKey);
  };
  // Search from the end, ignoring a partial last record after an interrupted write.
  for (int batch = 0; batch < 8 && search.end > 0 && !rating; ++batch) {
    const size_t length = std::min(search.end, sizeof(chunk));
    search.end -= length;
    if (!search.file.seekSet(search.end) || search.file.read(chunk, length) != static_cast<int>(length)) {
      ratingSearch.reset();
      return;
    }
    for (size_t i = length; i > 0; --i) {
      const char byte = chunk[i - 1];
      if (byte == '\n') {
        rating = readLine();
        if (rating) break;
        search.terminated = true;
        search.overlong = false;
        search.start = sizeof(search.line);
      } else if (search.terminated) {
        if (search.start == 0) {
          search.overlong = true;
        } else {
          search.line[--search.start] = byte;
        }
      }
    }
  }
  if (!rating && search.end != 0) return;
  if (!rating) rating = readLine();
  ratingSearch.reset();
  if (rating) {
    RenderLock lock(*this);
    lastRating = rating;
    const bool redraw = showingBack;
    lock.unlock();
    if (redraw) requestUpdate();
  }
}

bool FlashcardActivity::saveRating(const size_t position) const {
  if (position >= RATINGS.size()) return false;
  auto file = Storage.open(ratingLogPath().c_str(), O_WRONLY | O_CREAT | O_APPEND);
  if (!file) return false;

  // Start on a new line even if a previous write was interrupted.
  char record[RATING_LINE_BYTES];
  const int length = std::snprintf(record, sizeof(record), "\n%s,%s\n", ratingKey.c_str(), RATINGS[position].token);
  const bool written = length > 0 && static_cast<size_t>(length) < sizeof(record) &&
                       file.write(record, static_cast<size_t>(length)) == static_cast<size_t>(length);
  const bool closed = file.close();
  return written && closed;
}

int FlashcardActivity::drawImage(const char* name, const int centerX, const int top, const int maxWidth,
                                 const int maxHeight) {
  if (maxWidth < 1 || maxHeight < 1 || !isRelativeImagePath(name)) return 0;
  const auto path = bookPath.substr(0, bookPath.find_last_of('/') + 1) + name;
  JpegToFramebufferConverter decoder;
  ImageDimensions dimensions;
  if (!decoder.getDimensions(path, dimensions) || dimensions.width <= 0 || dimensions.height <= 0) return 0;

  const auto scale = std::min({1.0f, static_cast<float>(maxWidth) / dimensions.width,
                               static_cast<float>(maxHeight) / dimensions.height});
  const int width = std::max(1, static_cast<int>(dimensions.width * scale));
  const int height = std::max(1, static_cast<int>(dimensions.height * scale));
  RenderConfig config{centerX - width / 2, top, width, height};
  config.useExactDimensions = true;
  return decoder.decodeToFramebuffer(path, renderer, config) ? height : 0;
}

bool FlashcardActivity::drawCard(const char*& rightHoldHint) {
  const auto& face = showingBack ? card->back : card->front;
  const char* text = face.text.c_str();
  const char* image = face.image.c_str();
  const auto& quiz = card->quiz;
  if (quiz) {
    rightHoldHint = showingBack ? tr(STR_FLASHCARD_HOLD_QUESTION) : tr(STR_FLASHCARD_HOLD_ANSWER);
  }
  if (!*text && !*image && !(quiz && showingBack)) return false;

  const bool ratingFace = !quiz && showingBack;
  const bool hasRatingKeys = ratingFace && ratingStatus != RatingStatus::Saved;
  const auto area = cardArea(renderer, quiz || !showingBack || hasRatingKeys);
  int top = area.y + MARGIN;
  const int width = area.width - 2 * MARGIN;
  const int hintLineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int bottom = area.y + area.height - 2 * hintLineHeight - 2 * HINT_MARGIN;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  if (lineHeight <= 0) return false;
  const auto drawLines = [&](const char* value, int maxLines, int fontId = UI_12_FONT_ID, bool centered = false,
                             EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
    const int height = renderer.getLineHeight(fontId);
    if (height <= 0) return;
    maxLines = std::min(maxLines, (bottom - top) / height);
    if (maxLines <= 0 || !*value) return;
    for (const auto& row : renderer.wrappedText(fontId, value, width, maxLines, style)) {
      const int x = centered ? area.x + (area.width - renderer.getTextWidth(fontId, row.c_str(), style)) / 2
                             : area.x + MARGIN;
      renderer.drawText(fontId, x, top, row.c_str(), true, style);
      top += height;
    }
  };
  const auto drawFaceImage = [&](const int reservedHeight) {
    if (!*image) return false;
    top += MARGIN;
    const int height = drawImage(image, area.x + area.width / 2, top, width, bottom - top - reservedHeight);
    if (height == 0) {
      drawLines(tr(STR_FLASHCARD_IMAGE_ERROR), 1);
    } else {
      top += height;
    }
    return height > 0;
  };
  if (ratingFace) {
    if (ratingStatus == RatingStatus::Saved) {
      drawLines(tr(STR_FLASHCARD_RATING_SAVED), 1);
    } else if (ratingStatus == RatingStatus::WriteFailed) {
      drawLines(tr(STR_FLASHCARD_RATING_WRITE_FAILED), 1);
    }
    if (lastRating) {
      const std::string status = std::string(tr(STR_FLASHCARD_LAST_RATING)) + " " + I18N.get(RATINGS[*lastRating].label);
      drawLines(status.c_str(), 1);
    }
  }
  if (quiz && showingBack) {
    if (chosenAnswer) {
      const bool isCorrect = *chosenAnswer == quiz->correct;
      drawLines(isCorrect ? tr(STR_FLASHCARD_CORRECT) : tr(STR_FLASHCARD_INCORRECT), 1);
    }
    const auto index = quiz->correct;
    const std::string correctText = std::string(ANSWER_LABELS[index]) + ". " + quiz->choices[index];
    drawLines(correctText.c_str(), 2);
    top += MARGIN;
  }
  if (quiz && !showingBack) {
    const int optionCount = static_cast<int>(ANSWER_LABELS.size());
    const int imageSpace = *image ? MARGIN + 2 * lineHeight : 0;
    const int availableLines = (bottom - top - MARGIN - imageSpace) / lineHeight;
    if (availableLines < optionCount + (*text ? 1 : 0)) return false;
    drawLines(text, std::min(TEXT_LINES, availableLines - optionCount));
    const int optionHeight =
        std::clamp(bottom - top - MARGIN - imageSpace, optionCount * lineHeight, 2 * optionCount * lineHeight);
    const bool imageDrawn = drawFaceImage(MARGIN + optionHeight);
    top += MARGIN;
    for (size_t i = 0; i < ANSWER_LABELS.size(); ++i) {
      const std::string option = std::string(ANSWER_LABELS[i]) + ". " + quiz->choices[i];
      const int remainingOptions = optionCount - static_cast<int>(i) - 1;
      drawLines(option.c_str(), std::min(2, (bottom - top) / lineHeight - remainingOptions));
    }
    canAnswer = *text || imageDrawn;
    return true;
  }

  bool imageDrawn = false;
  if (quiz) {
    drawLines(text, TEXT_LINES);
    drawFaceImage(0);
  } else {
    const auto ipaPosition = SETTINGS.flashcardIpaPosition;
    const bool showIpa = ipaPosition == CrossPointSettings::IPA_BOTH ||
                         ipaPosition == (showingBack ? CrossPointSettings::IPA_BACK : CrossPointSettings::IPA_FRONT);
    const char* ipa = showIpa ? card->ipa.c_str() : "";
    const char* example = showingBack ? card->example.c_str() : "";
    if (!*image) top += std::max(0, (bottom - top) / 5);
    drawLines(text, TEXT_LINES, STUDY_HEADING_FONT, true, EpdFontFamily::BOLD);
    drawLines(ipa, 2, UI_12_FONT_ID, true);
    imageDrawn = drawFaceImage(*example ? HINT_MARGIN + lineHeight : 0);
    if (*example) {
      top += HINT_MARGIN;
      drawLines(example, 3, UI_12_FONT_ID, true);
    }
  }
  canRate = hasRatingKeys && (*text || imageDrawn);
  if (quiz) {
    navigationKeys = NavigationKeys::QuizAnswer;
  } else if (!showingBack) {
    navigationKeys = NavigationKeys::StudyFront;
  }
  return true;
}

void FlashcardActivity::drawSideHints(const char* rightHoldHint) const {
  const auto area = cardArea(renderer, canAnswer || navigationKeys != NavigationKeys::Hidden || canRate);
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int top = area.y + area.height - 2 * lineHeight - HINT_MARGIN;
  const int maxWidth = area.width / 2 - 2 * HINT_MARGIN;
  if (lineHeight <= 0 || maxWidth <= 0) return;

  const auto draw = [&](const char* label, const int y, const bool right) {
    if (!*label) return;
    const auto text = renderer.truncatedText(UI_10_FONT_ID, label, maxWidth);
    const int x = right ? area.x + area.width - HINT_MARGIN - renderer.getTextWidth(UI_10_FONT_ID, text.c_str())
                        : area.x + HINT_MARGIN;
    renderer.drawText(UI_10_FONT_ID, x, y, text.c_str());
  };
  if (lessonHasPrevious) draw(tr(STR_FLASHCARD_PREVIOUS), top, false);
  if (lessonHasNext) draw(tr(STR_FLASHCARD_NEXT), top, true);
  draw(tr(STR_FLASHCARD_HOLD_EXIT), top + lineHeight, false);
  draw(rightHoldHint, top + lineHeight, true);
}

void FlashcardActivity::render(RenderLock&&) {
  renderer.clearScreen();
  canAnswer = false;
  navigationKeys = NavigationKeys::Hidden;
  canRate = false;
  const char* rightHoldHint = tr(STR_FLASHCARD_HOLD_FLIP);
  if (!drawCard(rightHoldHint)) {
    renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, tr(STR_ERROR_GENERAL_FAILURE));
  }
  drawSideHints(rightHoldHint);
  if (canAnswer) {
    GUI.drawButtonHints(renderer, ANSWER_LABELS[0], ANSWER_LABELS[1], ANSWER_LABELS[2], ANSWER_LABELS[3]);
  } else if (canRate) {
    GUI.drawButtonHints(renderer, I18N.get(RATINGS[0].label), I18N.get(RATINGS[1].label), I18N.get(RATINGS[2].label),
                        I18N.get(RATINGS[3].label));
  } else if (navigationKeys != NavigationKeys::Hidden) {
    const char* secondKey = "";
    switch (navigationKeys) {
      case NavigationKeys::Hidden:
        break;
      case NavigationKeys::StudyFront:
        secondKey = tr(STR_FLASHCARD_FLIP);
        break;
      case NavigationKeys::QuizAnswer:
        secondKey = tr(STR_FLASHCARD_QUESTION_KEY);
        break;
    }
    GUI.drawButtonHints(renderer, tr(STR_FLASHCARD_EXIT), secondKey,
                        lessonHasPrevious ? tr(STR_FLASHCARD_PREV_KEY) : "",
                        lessonHasNext ? tr(STR_FLASHCARD_NEXT_KEY) : "");
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
