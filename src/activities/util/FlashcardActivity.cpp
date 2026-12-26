#include "FlashcardActivity.h"

#include <ArduinoJson.h>
#include <Epub/converters/JpegToFramebufferConverter.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <array>
#include <cstdio>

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
constexpr std::array<const char*, 4> RATING_RECORDS = {"again", "hard", "good", "easy"};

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

FlashcardActivity::FlashcardActivity(GfxRenderer& renderer, MappedInputManager& input, const std::string& path)
    : Activity("Flashcard", renderer, input), deckPath(path) {}

void FlashcardActivity::onEnter() {
  Activity::onEnter();
  requestUpdate();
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
    if (position < 0) return;

    RenderLock lock(*this);
    if (canAnswer) {
      chosenAnswer = static_cast<size_t>(position);
      showingBack = true;
      canAnswer = false;
    } else if (rateableCardId) {
      const bool saved = saveRating(*rateableCardId, static_cast<size_t>(position));
      ratingStatus = saved ? RatingStatus::Saved : RatingStatus::WriteFailed;
      if (saved) rateableCardId.reset();
      lock.unlock();
      if (saved) moveCard(true);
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
  rateableCardId.reset();
  lock.unlock();
  requestUpdate();
}

void FlashcardActivity::moveCard(const bool forward) {
  HalFile file;
  if (!Storage.openFileForRead("Flashcard", deckPath, file)) return;

  uint32_t next = offset;
  if (forward) {
    if (!file.seekSet(offset)) return;
    int byte;
    size_t length = 0;
    do {
      byte = file.read();
      if (byte >= 0 && byte != '\n' && ++length > MAX_LINE_BYTES) return;
    } while (byte >= 0 && byte != '\n');
    if (byte < 0 || file.position() >= file.size()) return;
    next = file.position();
  } else {
    if (offset == 0) return;
    next = offset - 1;
    while (next > 0) {
      if (offset - 1 - next > MAX_LINE_BYTES) return;
      if (!file.seekSet(next - 1)) return;
      const int byte = file.read();
      if (byte < 0) return;
      if (byte == '\n') break;
      --next;
    }
  }

  RenderLock lock(*this);
  offset = next;
  showingBack = false;
  canAnswer = false;
  navigationKeys = NavigationKeys::Hidden;
  chosenAnswer.reset();
  rateableCardId.reset();
  ratingStatus = RatingStatus::Pending;
  lock.unlock();
  requestUpdate();
}

bool FlashcardActivity::saveRating(const uint32_t id, const size_t position) const {
  if (position >= RATING_RECORDS.size()) return false;
  const auto path = deckPath.substr(0, deckPath.find_last_of('/') + 1) + ".flashcard-progress-v1.csv";
  auto file = Storage.open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND);
  if (!file) return false;

  // Start on a new line even if a previous write was interrupted.
  char record[32];
  const int length = std::snprintf(record, sizeof(record), "\n%lu,%s\n", static_cast<unsigned long>(id),
                                   RATING_RECORDS[position]);
  const bool written = length > 0 && static_cast<size_t>(length) < sizeof(record) &&
                       file.write(record, static_cast<size_t>(length)) == static_cast<size_t>(length);
  const bool closed = file.close();
  return written && closed;
}

int FlashcardActivity::drawImage(const char* name, const int centerX, const int top, const int maxWidth,
                                 const int maxHeight) {
  if (maxWidth < 1 || maxHeight < 1 || !isRelativeImagePath(name)) return 0;
  const auto path = deckPath.substr(0, deckPath.find_last_of('/') + 1) + name;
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

bool FlashcardActivity::drawCard(bool& hasNext, const char*& rightHoldHint) {
  HalFile file;
  if (!Storage.openFileForRead("Flashcard", deckPath, file) || !file.seekSet(offset)) return false;

  size_t length = 0;
  bool validText = true;
  int byte;
  while ((byte = file.read()) >= 0 && byte != '\n') {
    if (length == MAX_LINE_BYTES) return false;
    if (byte == 0) validText = false;
    line[length++] = static_cast<char>(byte);
  }
  hasNext = byte == '\n' && file.position() < file.size();
  file.close();
  if (!validText) return false;
  line[length] = '\0';

  const char* textField = showingBack ? "back" : "front";
  const char* imageField = showingBack ? "backImage" : "frontImage";
  JsonDocument filter;
  filter[textField] = true;
  filter[imageField] = true;
  filter["choices"] = true;
  filter["answer"] = true;
  filter["id"] = true;
  filter["ipa"] = true;
  if (showingBack) filter["example"] = true;
  JsonDocument card;
  if (deserializeJson(card, line, length, DeserializationOption::Filter(filter))) return false;

  const char* text = card[textField] | "";
  const char* image = card[imageField] | "";
  const auto choices = card["choices"].as<JsonArrayConst>();
  const bool quiz = !card["choices"].isNull() || !card["answer"].isNull();
  const char* answer = card["answer"] | "";
  const auto correct = std::find_if(ANSWER_LABELS.begin(), ANSWER_LABELS.end(),
                                    [answer](const char* label) { return std::string_view(answer) == label; });
  if (quiz) {
    if (choices.size() != ANSWER_LABELS.size() || correct == ANSWER_LABELS.end()) return false;
    for (const auto option : choices) {
      const char* value = option | "";
      if (!*value) return false;
    }
    rightHoldHint = showingBack ? tr(STR_FLASHCARD_HOLD_QUESTION) : tr(STR_FLASHCARD_HOLD_ANSWER);
  }
  if (!*text && !*image && !(quiz && showingBack)) return false;

  const bool ratingFace = !quiz && showingBack;
  const bool hasRatingKeys = ratingFace && card["id"].is<uint32_t>() && ratingStatus != RatingStatus::Saved;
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
    } else if (!hasRatingKeys) {
      drawLines(tr(STR_FLASHCARD_RATING_NEEDS_ID), 1);
    } else if (ratingStatus == RatingStatus::WriteFailed) {
      drawLines(tr(STR_FLASHCARD_RATING_WRITE_FAILED), 1);
    }
  }
  if (quiz && showingBack) {
    if (chosenAnswer) {
      const bool isCorrect = *chosenAnswer == static_cast<size_t>(correct - ANSWER_LABELS.begin());
      drawLines(isCorrect ? tr(STR_FLASHCARD_CORRECT) : tr(STR_FLASHCARD_INCORRECT), 1);
    }
    const auto index = static_cast<size_t>(correct - ANSWER_LABELS.begin());
    const std::string correctText = std::string(*correct) + ". " + (choices[index] | "");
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
      const std::string option = std::string(ANSWER_LABELS[i]) + ". " + (choices[i] | "");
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
    const char* ipa = showIpa ? (card["ipa"] | "") : "";
    const char* example = showingBack ? (card["example"] | "") : "";
    if (!*image) top += std::max(0, (bottom - top) / 5);
    drawLines(text, TEXT_LINES, STUDY_HEADING_FONT, true, EpdFontFamily::BOLD);
    drawLines(ipa, 2, UI_12_FONT_ID, true);
    imageDrawn = drawFaceImage(*example ? HINT_MARGIN + lineHeight : 0);
    if (*example) {
      top += HINT_MARGIN;
      drawLines(example, 3, UI_12_FONT_ID, true);
    }
  }
  if (hasRatingKeys && (*text || imageDrawn)) rateableCardId = card["id"].as<uint32_t>();
  if (quiz) {
    navigationKeys = NavigationKeys::QuizAnswer;
  } else if (!showingBack) {
    navigationKeys = NavigationKeys::StudyFront;
  }
  return true;
}

void FlashcardActivity::drawSideHints(const bool hasNext, const char* rightHoldHint) const {
  const auto area =
      cardArea(renderer, canAnswer || navigationKeys != NavigationKeys::Hidden || rateableCardId.has_value());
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
  if (offset > 0) draw(tr(STR_FLASHCARD_PREVIOUS), top, false);
  if (hasNext) draw(tr(STR_FLASHCARD_NEXT), top, true);
  draw(tr(STR_FLASHCARD_HOLD_EXIT), top + lineHeight, false);
  draw(rightHoldHint, top + lineHeight, true);
}

void FlashcardActivity::render(RenderLock&&) {
  renderer.clearScreen();
  canAnswer = false;
  navigationKeys = NavigationKeys::Hidden;
  rateableCardId.reset();
  bool hasNext = false;
  const char* rightHoldHint = tr(STR_FLASHCARD_HOLD_FLIP);
  if (!drawCard(hasNext, rightHoldHint)) {
    renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, tr(STR_ERROR_GENERAL_FAILURE));
  }
  drawSideHints(hasNext, rightHoldHint);
  if (canAnswer) {
    GUI.drawButtonHints(renderer, ANSWER_LABELS[0], ANSWER_LABELS[1], ANSWER_LABELS[2], ANSWER_LABELS[3]);
  } else if (rateableCardId) {
    GUI.drawButtonHints(renderer, tr(STR_FLASHCARD_AGAIN), tr(STR_FLASHCARD_HARD), tr(STR_FLASHCARD_GOOD),
                        tr(STR_FLASHCARD_EASY));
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
                        offset > 0 ? tr(STR_FLASHCARD_PREV_KEY) : "", hasNext ? tr(STR_FLASHCARD_NEXT_KEY) : "");
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
