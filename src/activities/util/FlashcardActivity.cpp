#include "FlashcardActivity.h"

#include <Epub/converters/JpegToFramebufferConverter.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <HalTiltSensor.h>
#include <I18n.h>
#include <Memory.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>

#include "CrossPointSettings.h"
#include "LessonProgress.h"
#include "StudyClock.h"
#include "StudyText.h"
#include "components/UITheme.h"
#include "components/icons/customListIcons.h"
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
constexpr unsigned long HOLD_MS = 300;
constexpr std::array<const char*, 4> ANSWER_LABELS = {"A", "B", "C", "D"};
constexpr std::array<StrId, 4> RATINGS = {StrId::STR_FLASHCARD_AGAIN, StrId::STR_FLASHCARD_HARD,
                                          StrId::STR_FLASHCARD_GOOD, StrId::STR_FLASHCARD_EASY};

Rect cardArea(GfxRenderer& renderer, const bool hasFrontKeys) {
  return UITheme::getInstance().getScreenSafeArea(renderer, hasFrontKeys && !BaseTheme::buttonHintsHidden());
}

void drawCardFrame(GfxRenderer& renderer, const Rect& frame, int step, int radius, int thickness) {
  const int rearLayers = step > 0 ? 2 : 0;
  for (int layer = rearLayers; layer >= 0; --layer) {
    const int x = frame.x + layer * step;
    const int y = frame.y + layer * step;
    if (layer != rearLayers) renderer.fillRoundedRect(x, y, frame.width, frame.height, radius, Color::White);
    const int layerThickness = layer == 0 ? thickness : std::min(thickness, 2);
    renderer.drawRoundedRect(x, y, frame.width, frame.height, layerThickness, radius, true);
  }
}

void drawCardIcon(GfxRenderer& renderer, const Rect& frame, int badge, bool quiz, bool back) {
  const int radius = badge / 3;
  const int w = badge * 4 / 3;
  renderer.fillRoundedRect(frame.x, frame.y, w, badge, radius, true, false, false, true, Color::Black);
  if (quiz) {
    const char* symbol = back ? "!" : "?";
    const int x = frame.x + (w - renderer.getTextWidth(STUDY_HEADING_FONT, symbol)) / 2;
    renderer.drawText(STUDY_HEADING_FONT, x, frame.y + (badge - renderer.getLineHeight(STUDY_HEADING_FONT)) / 2,
                      symbol, false);
    return;
  }
  const int size = badge / 2;
  const int offset = size / 3;
  const int x = frame.x + (w - size - offset) / 2;
  const int y = frame.y + (badge - size - offset) / 2;
  renderer.fillRect(x + offset, y, size, size, !back);
  renderer.drawRect(x + offset, y, size, size, 2, false);
  renderer.fillRect(x, y + offset, size, size, back);
  renderer.drawRect(x, y + offset, size, size, 2, false);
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

FlashcardActivity::FlashcardActivity(GfxRenderer& renderer, MappedInputManager& input, const std::string& root,
                                     std::unique_ptr<Card> card, std::string ratingKey, const bool lessonHasPrevious,
                                     const bool lessonHasNext, const Mode mode, const lessonProgress::Card studyCard,
                                     const lessonProgress::StudyDay day, const lessonProgress::DailyUse dailyUse,
                                     TestQuestion* testQuestion)
    : Activity("Flashcard", renderer, input),
      bookRoot(root),
      card(std::move(card)),
      ratingKey(std::move(ratingKey)),
      lessonHasPrevious(lessonHasPrevious),
      lessonHasNext(lessonHasNext),
      mode(mode),
      studyCard(studyCard),
      day(day),
      dailyUse(dailyUse),
      testQuestion(testQuestion) {}

FlashcardActivity::~FlashcardActivity() = default;

void FlashcardActivity::onEnter() {
  Activity::onEnter();
  if (mode == Mode::Test) {
    lastDisplayedTestSeconds = TestQuestion::displaySeconds(testQuestion->remainingSeconds(millis()));
    if (lastDisplayedTestSeconds == 0) {
      finish();
      return;
    }
    if (!testQuestion->startedAt) {
      requestUpdateAndWait();
      RenderLock lock(*this);
      testQuestion->startedAt = millis();
      return;
    }
  } else if (!card->quiz || mode != Mode::Browse) {
    startRatingSearch();
  }
  requestUpdate();
}

void FlashcardActivity::onExit() {
  ratingSearch.reset();
  Activity::onExit();
}

void FlashcardActivity::loop() {
  if (mode == Mode::Test) {
    loopTest();
    return;
  }
  using Button = MappedInputManager::Button;
  bool tilted = false;
  if (SETTINGS.tiltToFlipCard && acceptsTiltToFlip()) {
    const bool forward = halTiltSensor.wasTiltedForward();
    const bool backward = halTiltSensor.wasTiltedBack();
    tilted = forward || backward;
  }
  if (mappedInput.wasLongPressed(Button::Up, HOLD_MS)) {
    finish();
  } else if (mappedInput.wasBackGesture()) {
    finish();
  } else if (mappedInput.wasLongPressed(Button::Down, HOLD_MS)) {
    flipCard();
  } else if (mappedInput.wasReleased(Button::Up)) {
    moveCard(false);
  } else if (mappedInput.wasReleased(Button::Down)) {
    moveCard(true);
  } else {
    const int position = mappedInput.getReleasedFrontButtonPosition();
    if (position < 0) {
      if (tilted) flipCard();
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
      const auto currentTime = mode == Mode::Practice ? 0 : lessonProgress::now();
      if (mode == Mode::Review && currentTime != 0 && !day.contains(currentTime)) {
        lock.unlock();
        setResult(ActivityResult{LessonTurn::DayChanged});
        finish();
        return;
      }
      auto record = lessonProgress::schedule(ratingKey, rating, currentTime, studyCard, mode == Mode::Review);
      record.dailyUse = dailyUse;
      const bool saved = currentTime != 0 && lessonProgress::append(ratingLogPath(), record);
      const bool sessionOnly = currentTime == 0 && mode != Mode::Review;
      const bool accepted = saved || sessionOnly;
      if (currentTime == 0) {
        ratingStatus = sessionOnly ? RatingStatus::SessionOnly : RatingStatus::ClockUnavailable;
      } else {
        ratingStatus = saved ? RatingStatus::Saved : RatingStatus::WriteFailed;
      }
      if (accepted) {
        lastRating = rating;
        canRate = false;
      }
      lock.unlock();
      if (accepted && mode != Mode::Browse) {
        if (mode == Mode::Review) {
          setResult(ActivityResult{LessonRating{record.dueAt, record.stage}});
        } else {
          setResult(ActivityResult{rating == 0 ? LessonTurn::Again : LessonTurn::Rated});
        }
        finish();
        return;
      }
      if (accepted) {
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

void FlashcardActivity::loopTest() {
  using Button = MappedInputManager::Button;
  const auto remaining = testQuestion->remainingSeconds(millis());
  if (!remaining || mappedInput.wasLongPressed(Button::Down, HOLD_MS) || mappedInput.wasBackGesture()) {
    finish();
    return;
  }
  if (mappedInput.wasReleased(Button::Up)) {
    moveCard(false);
  } else if (mappedInput.wasReleased(Button::Down)) {
    moveCard(true);
  } else if (const int position = mappedInput.getReleasedFrontButtonPosition(); position >= 0 && canAnswer) {
    RenderLock lock(*this);
    testQuestion->choice = static_cast<uint8_t>(position);
    lock.unlock();
    requestUpdate();
  }
  const auto displayed = TestQuestion::displaySeconds(remaining);
  if (displayed != lastDisplayedTestSeconds) {
    lastDisplayedTestSeconds = displayed;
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
  const auto id = std::string_view(ratingKey).substr(0, ratingKey.find('/'));
  return card->quiz ? lessonProgress::path(bookRoot, std::string(id) + "-quiz")
                    : lessonProgress::path(bookRoot, id);
}

void FlashcardActivity::startRatingSearch() {
  auto file = Storage.open(ratingLogPath().c_str());
  if (file && !file.isDirectory() && file.size() > 0) {
    ratingSearch = makeUniqueNoThrow<lessonProgress::Reader>(std::move(file));
  }
}

void FlashcardActivity::advanceRatingSearch() {
  if (!ratingSearch) return;
  size_t budget = 4;
  while (const auto record = ratingSearch->next(budget)) {
    if (record->key != ratingKey) continue;
    RenderLock lock(*this);
    lastRating = record->rating;
    ratingSearch.reset();
    const bool redraw = showingBack;
    lock.unlock();
    if (redraw) requestUpdate();
    return;
  }
  if (ratingSearch->done()) ratingSearch.reset();
}

bool FlashcardActivity::drawCard(const char*& rightHoldHint) {
  const auto& face = showingBack ? card->back : card->front;
  const char* text = face.text.c_str();
  const char* image = face.image.c_str();
  const auto& quiz = card->quiz;
  if (mode == Mode::Test) {
    rightHoldHint = tr(STR_STUDY_TEST_HOLD_SUBMIT);
  } else if (quiz) {
    rightHoldHint = showingBack ? tr(STR_FLASHCARD_HOLD_QUESTION) : tr(STR_FLASHCARD_HOLD_ANSWER);
  }
  if (!face.hasContent() && !(quiz && showingBack)) return false;

  const bool ratingFace =
      mode != Mode::Test && showingBack && (!quiz || (mode != Mode::Browse && chosenAnswer.has_value()));
  const bool hasRatingKeys =
      ratingFace && ratingStatus != RatingStatus::Saved && ratingStatus != RatingStatus::SessionOnly;
  auto area = cardArea(renderer, true);
  if (testQuestion) {
    const auto seconds = TestQuestion::displaySeconds(testQuestion->remainingSeconds(millis()));
    char position[25];
    char time[16];
    std::snprintf(position, sizeof(position), "%zu / %zu", testQuestion->position, testQuestion->total);
    std::snprintf(time, sizeof(time), "%lu:%02lu", static_cast<unsigned long>(seconds / 60),
                  static_cast<unsigned long>(seconds % 60));
    const int statusHeight = renderer.getLineHeight(UI_12_FONT_ID);
    constexpr int iconSize = 16;
    constexpr int gap = 6;
    const int positionX = area.x + MARGIN;
    const int timeWidth = renderer.getTextWidth(UI_12_FONT_ID, time, EpdFontFamily::BOLD);
    const int positionWidth = renderer.getTextWidth(UI_12_FONT_ID, position, EpdFontFamily::BOLD);
    const int clockX = std::max(area.x + (area.width - iconSize - gap - timeWidth) / 2,
                                positionX + positionWidth + gap);
    renderer.drawText(UI_12_FONT_ID, positionX, area.y, position, true, EpdFontFamily::BOLD);
    drawStudyClock(renderer, clockX, area.y + (statusHeight - iconSize) / 2, iconSize);
    renderer.drawText(UI_12_FONT_ID, clockX + iconSize + gap, area.y, time, true, EpdFontFamily::BOLD);
    area.y += statusHeight;
    area.height -= statusHeight;
  }
  const int hintLineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  int bottom = area.y + area.height - 2 * hintLineHeight - 2 * HINT_MARGIN;
  const int contentFont = SETTINGS.getStudyContentFontId();
  const int lineHeight = studyLineHeight(renderer, contentFont);
  if (lineHeight <= 0) return false;
  int top = area.y + MARGIN;
  const int badge = renderer.getLineHeight(STUDY_HEADING_FONT) + 2 * HINT_MARGIN;
  const bool showIcon = SETTINGS.showStudyCardIcon;
  const bool showPosition = mode == Mode::Browse && card->browsePosition != 0;
  const bool showPartOfSpeech = !quiz && showingBack && !card->partOfSpeech.isEmpty();
  const int headerLine = renderer.getLineHeight(UI_12_FONT_ID);
  const int headerHeight = (static_cast<int>(showPosition) + static_cast<int>(showPartOfSpeech)) * headerLine;
  const int headerBand = showIcon ? badge : headerHeight;
  const int iconWidth = showIcon ? badge * 4 / 3 : 0;
  const int step = SETTINGS.stackStudyCards ? std::max(3, hintLineHeight / 3) : 0;
  const int inset = HINT_MARGIN + step;
  const int frameHeight = bottom - area.y - HINT_MARGIN - 2 * step;
  const int minContent =
      quiz && !showingBack ? 5 * lineHeight + MARGIN + (*image ? MARGIN + lineHeight : 0) : 3 * lineHeight;
  // Keep the original layout when the frame would crowd out the answer choices.
  const int minFrameWidth = showIcon ? 2 * badge : 2 * MARGIN;
  if (frameHeight >= headerBand + 2 * HINT_MARGIN + minContent && area.width > 2 * inset + minFrameWidth) {
    area.x += HINT_MARGIN;
    area.y += HINT_MARGIN;
    area.width -= 2 * inset;
    area.height = frameHeight;
    constexpr std::array borderThickness = {1, 2, 3};
    const auto border = SETTINGS.studyCardBorder;
    const int thickness =
        border < borderThickness.size() ? borderThickness[border] : borderThickness[CrossPointSettings::CARD_BORDER_STANDARD];
    drawCardFrame(renderer, area, step, badge / 3, thickness);
    if (showIcon) drawCardIcon(renderer, area, badge, quiz.has_value(), showingBack);
    if (showPosition || showPartOfSpeech) {
      const int right = area.x + area.width - MARGIN;
      const int headerWidth = area.width - iconWidth - 2 * MARGIN;
      const auto drawHeader = [&](const char* label, int y, EpdFontFamily::Style style) {
        const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, label, style);
        if (textWidth <= headerWidth) renderer.drawText(UI_12_FONT_ID, right - textWidth, y, label, true, style);
      };
      const int headerY = area.y + std::max(0, (headerBand - headerHeight) / 2);
      if (showPosition) {
        char position[48];
        std::snprintf(position, sizeof(position), "%zu / %zu", card->browsePosition, card->browseTotal);
        drawHeader(position, headerY, EpdFontFamily::REGULAR);
      }
      if (showPartOfSpeech) {
        drawHeader(card->partOfSpeech.c_str(), headerY + (showPosition ? headerLine : 0), EpdFontFamily::ITALIC);
      }
    }
    top = area.y + headerBand + HINT_MARGIN;
    bottom = area.y + area.height - HINT_MARGIN;
  }
  const int width = area.width - 2 * MARGIN;
  const int imageHeightLimit = (bottom - top) / 2;
  bool measureOnly = false;
  String row;
  const auto drawLines = [&](std::string_view value, int maxLines, int fontId, bool centered = false,
                             EpdFontFamily::Style style = EpdFontFamily::REGULAR,
                             StudyTextMode mode = StudyTextMode::Markdown) {
    const int height = studyLineHeight(renderer, fontId, mode);
    if (height <= 0) return;
    maxLines = std::min(maxLines, (bottom - top) / height);
    if (maxLines <= 0 || width <= 0) return;
    StudyTextCursor cursor;
    cursor.mode = mode;
    while (cursor.offset < value.size() && maxLines-- > 0) {
      const auto rowStart = cursor;
      StudyTextRow layout;
      if (!wrapStudyRow(renderer, value, fontId, width, style, cursor, row, layout)) return;
      const bool clipped = cursor.offset < value.size() && maxLines == 0;
      constexpr const char* ELLIPSIS = "…";
      const int ellipsisWidth = clipped ? renderer.getTextAdvanceX(fontId, ELLIPSIS, style) : 0;
      if (clipped) {
        cursor = rowStart;
        if (!wrapStudyRow(renderer, value, fontId, width - ellipsisWidth, style, cursor, row, layout)) return;
      }
      const int x = centered ? area.x + (area.width - layout.width - ellipsisWidth) / 2 : area.x + MARGIN;
      if (!measureOnly && !drawStudyRow(renderer, value, fontId, x, top, style, rowStart, row, layout)) return;
      if (!measureOnly && clipped && layout.width + ellipsisWidth <= width) {
        const int ellipsisY = top + studyAscender(renderer, fontId, mode) - renderer.getFontAscenderSize(fontId);
        renderer.drawText(fontId, x + layout.width, ellipsisY, ELLIPSIS, true, style);
      }
      top += height;
    }
  };
  const auto drawLabel = [&](const char* label, int lines) {
    drawLines(label, lines, UI_12_FONT_ID, false, EpdFontFamily::REGULAR, StudyTextMode::Literal);
  };
  std::string imagePath;
  std::optional<ImageDimensions> imageDimensions;
  const auto drawImage = [&](const int maxHeight) {
    if (width < 1 || maxHeight < 1) return 0;
    if (!imageDimensions) {
      imageDimensions.emplace();
      if (isRelativeImagePath(image)) {
        imagePath = bookRoot + image;
        if (!JpegToFramebufferConverter::getDimensionsStatic(imagePath, *imageDimensions)) *imageDimensions = {};
      }
    }
    const auto dimensions = *imageDimensions;
    if (dimensions.width <= 0 || dimensions.height <= 0) return 0;
    const auto scale = std::min({1.0f, static_cast<float>(width) / dimensions.width,
                                 static_cast<float>(maxHeight) / dimensions.height});
    const int imageWidth = std::max(1, static_cast<int>(dimensions.width * scale));
    const int imageHeight = std::max(1, static_cast<int>(dimensions.height * scale));
    if (measureOnly) return imageHeight;
    RenderConfig config{area.x + area.width / 2 - imageWidth / 2, top, imageWidth, imageHeight};
    config.useExactDimensions = true;
    JpegToFramebufferConverter decoder;
    if (decoder.decodeToFramebuffer(imagePath, renderer, config)) return imageHeight;
    renderer.fillRect(config.x, config.y, imageWidth, imageHeight, false);
    return 0;
  };
  const auto drawFaceImageContent = [&](const int reservedHeight) {
    if (!*image) return false;
    top += MARGIN;
    const int availableHeight = bottom - top - reservedHeight;
    const int height = drawImage(std::min(availableHeight, imageHeightLimit));
    if (height > 0) {
      top += height;
      return true;
    }
    if (availableHeight < studyLineHeight(renderer, UI_12_FONT_ID, StudyTextMode::Literal)) return false;
    const int fallbackTop = top;
    const bool hasAlt = !face.imageAlt.isEmpty();
    drawLabel(hasAlt ? face.imageAlt.c_str() : tr(STR_FLASHCARD_IMAGE_ERROR), 1);
    return hasAlt && top > fallbackTop;
  };
  if (ratingFace) {
    if (ratingStatus == RatingStatus::Saved) {
      drawLabel(tr(STR_FLASHCARD_RATING_SAVED), 1);
    } else if (ratingStatus == RatingStatus::SessionOnly) {
      drawLabel(tr(STR_STUDY_SESSION_ONLY), 1);
    } else if (ratingStatus == RatingStatus::ClockUnavailable) {
      drawLabel(tr(STR_STUDY_CLOCK_UNAVAILABLE), 2);
    } else if (ratingStatus == RatingStatus::WriteFailed) {
      drawLabel(tr(STR_FLASHCARD_RATING_WRITE_FAILED), 1);
    }
    if (lastRating && (!hasRatingKeys || BaseTheme::buttonHintsHidden())) {
      const std::string status = std::string(tr(STR_FLASHCARD_LAST_RATING)) + " " + I18N.get(RATINGS[*lastRating]);
      drawLabel(status.c_str(), 1);
    }
  }
  if (quiz && showingBack) {
    if (chosenAnswer) {
      const bool isCorrect = *chosenAnswer == quiz->correct;
      drawLabel(isCorrect ? tr(STR_FLASHCARD_CORRECT) : tr(STR_FLASHCARD_INCORRECT), 1);
    }
    const auto index = quiz->correct;
    drawLines(quiz->choices[index].c_str(), 2, contentFont);
    top += MARGIN;
  }
  if (quiz && !showingBack) {
    const int optionCount = static_cast<int>(ANSWER_LABELS.size());
    const int availableHeight = bottom - top - MARGIN;
    const int requiredTextHeight = (optionCount + (*text ? 1 : 0)) * lineHeight;
    if (availableHeight < requiredTextHeight) return false;

    const int imageSpace =
        *image ? std::min(MARGIN + imageHeightLimit, availableHeight - requiredTextHeight) : 0;
    if (*image && imageSpace <= MARGIN) return false;
    const int availableLines = (availableHeight - imageSpace) / lineHeight;
    drawLines(text, std::min(TEXT_LINES, availableLines - optionCount), contentFont, false, EpdFontFamily::BOLD);
    const int optionHeight =
        std::clamp(bottom - top - MARGIN - imageSpace, optionCount * lineHeight, 2 * optionCount * lineHeight);
    const bool imageContentDrawn = drawFaceImageContent(MARGIN + optionHeight);
    top += MARGIN;
    for (size_t i = 0; i < ANSWER_LABELS.size(); ++i) {
      const int remainingOptions = optionCount - static_cast<int>(i) - 1;
      const auto style = testQuestion && testQuestion->choice == i ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
      drawLines(quiz->choices[i].c_str(), std::min(2, (bottom - top) / lineHeight - remainingOptions), contentFont,
                false, style);
      if (remainingOptions > 0) {
        top += std::clamp((bottom - top - 2 * remainingOptions * lineHeight) / remainingOptions, 0, HINT_MARGIN);
      }
    }
    canAnswer = *text || imageContentDrawn;
    return true;
  }

  bool imageContentDrawn = false;
  if (quiz) {
    drawLines(text, TEXT_LINES, contentFont);
    drawFaceImageContent(0);
  } else {
    const auto ipaPosition = SETTINGS.flashcardIpaPosition;
    const bool showIpa = ipaPosition == CrossPointSettings::IPA_BOTH ||
                         ipaPosition == (showingBack ? CrossPointSettings::IPA_BACK : CrossPointSettings::IPA_FRONT);
    const char* ipa = showIpa ? card->ipa.c_str() : "";
    const std::string_view body(text, face.text.length());
    const auto drawIpa = [&] {
      drawLines(ipa, 2, UI_12_FONT_ID, true, EpdFontFamily::REGULAR, StudyTextMode::Literal);
    };
    const auto layoutFace = [&] {
      bool drewMainText = false;
      const auto drawParagraphs = [&](std::string_view paragraphs) {
        while (!paragraphs.empty() && top < bottom) {
          const auto newline = paragraphs.find('\n');
          const auto paragraph = paragraphs.substr(0, newline);
          if (drewMainText) {
            top += HINT_MARGIN;
            drawLines(paragraph, TEXT_LINES, contentFont, true);
          } else {
            drawLines(paragraph, TEXT_LINES, STUDY_HEADING_FONT, true, EpdFontFamily::BOLD);
            drawIpa();
            drewMainText = true;
          }
          if (newline == paragraphs.npos) break;
          paragraphs.remove_prefix(newline + 1);
        }
      };

      if (body.empty()) drawIpa();
      size_t offset = 0;
      bool drewExample = false;
      for (size_t i = 0; i < face.insertCount; ++i) {
        const auto& insert = face.inserts[i];
        drawParagraphs(body.substr(offset, insert.offset - offset));
        offset = insert.offset;
        switch (insert.kind) {
          case Face::InsertKind::Image: {
            const int nextTextHeight = drewMainText ? lineHeight : renderer.getLineHeight(STUDY_HEADING_FONT);
            const int textSpace = offset < body.size() ? HINT_MARGIN + nextTextHeight : 0;
            const int exampleSpace = !drewExample && !face.example.isEmpty() ? HINT_MARGIN + lineHeight : 0;
            const int reserved = textSpace + exampleSpace;
            if (bottom - top > MARGIN + reserved) imageContentDrawn = drawFaceImageContent(reserved);
            break;
          }
          case Face::InsertKind::Example:
          case Face::InsertKind::LegacyExample:
            if (!face.example.isEmpty()) {
              const int dividerGap = HINT_MARGIN + HINT_MARGIN / 2;
              if (showingBack && bottom - top >= 2 * dividerGap + 2 * lineHeight) {
                const int center = area.x + area.width / 2;
                if (!measureOnly) {
                  renderer.drawLine(center - width / 10, top + dividerGap, center + width / 10, top + dividerGap);
                }
                top += 2 * dividerGap;
              } else {
                top += HINT_MARGIN;
              }
              std::string_view example(face.example.c_str(), face.example.length());
              while (!example.empty() && bottom - top >= lineHeight) {
                const auto split = example.find('\n');
                const int reserve = split == example.npos ? 0 : 1;
                drawLines(example.substr(0, split), std::min(3, std::max(1, (bottom - top) / lineHeight - reserve)),
                          contentFont, true);
                if (split == example.npos) break;
                example.remove_prefix(split + 1);
                if (bottom - top >= lineHeight + HINT_MARGIN) top += HINT_MARGIN;
              }
            }
            drewExample = true;
            break;
        }
      }
      drawParagraphs(body.substr(offset));
    };
    // Measure wrapped text and image bounds before placing the group.
    const int start = top;
    measureOnly = true;
    layoutFace();
    top = start + std::max(0, (bottom - top) / 2);
    measureOnly = false;
    imageContentDrawn = false;
    layoutFace();
  }
  canRate = hasRatingKeys && (quiz || *text || imageContentDrawn || !face.example.isEmpty());
  if (quiz) {
    navigationKeys = NavigationKeys::QuizAnswer;
  } else if (!hasRatingKeys) {
    navigationKeys = NavigationKeys::StudyCard;
  }
  return true;
}

void FlashcardActivity::drawSideHints(const char* rightHoldHint) const {
  const auto area = cardArea(renderer, canAnswer || navigationKeys != NavigationKeys::Hidden || canRate);
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int top = area.y + area.height - 2 * lineHeight - HINT_MARGIN;
  int maxWidth = area.width / 2 - 2 * HINT_MARGIN;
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
  if ((mode == Mode::Review || mode == Mode::Practice) && SETTINGS.showCardCounts) {
    const auto& counts = card->counts;
    using Use = lessonProgress::DailyUse;
    const Use groups[] = {Use::New, Use::None, Use::Review};
    const unsigned values[] = {counts.fresh, counts.learning, counts.review};
    char numbers[3][11];
    int widths[3];
    const int plus = renderer.getTextWidth(UI_10_FONT_ID, "+");
    const int gap = plus + HINT_MARGIN;
    int total = 2 * gap;
    for (int i = 0; i < 3; ++i) {
      std::snprintf(numbers[i], sizeof(numbers[i]), "%u", values[i]);
      widths[i] = renderer.getTextWidth(UI_10_FONT_ID, numbers[i]);
      total += widths[i];
    }
    if (total < area.width - 4 * HINT_MARGIN) {
      maxWidth = (area.width - total) / 2 - 2 * HINT_MARGIN;
      int x = area.x + (area.width - total) / 2;
      for (int i = 0; i < 3; ++i) {
        if (i) {
          renderer.drawText(UI_10_FONT_ID, x + HINT_MARGIN / 2, top + lineHeight, "+");
          x += gap;
        }
        renderer.drawText(UI_10_FONT_ID, x, top + lineHeight, numbers[i]);
        if (counts.active == groups[i]) renderer.fillRect(x, top + 2 * lineHeight - 1, widths[i], 2);
        x += widths[i];
      }
    }
  }
  if (mode != Mode::Test) draw(tr(STR_FLASHCARD_HOLD_EXIT), top + lineHeight, false);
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
    const ButtonHintMark mark =
        lastRating ? ButtonHintMark{static_cast<int>(*lastRating), &icon_rating_check_14} : ButtonHintMark{-1, nullptr};
    GUI.drawButtonHints(renderer, I18N.get(RATINGS[0]), I18N.get(RATINGS[1]), I18N.get(RATINGS[2]),
                        I18N.get(RATINGS[3]), mark);
  } else if (navigationKeys != NavigationKeys::Hidden) {
    const char* secondKey = "";
    switch (navigationKeys) {
      case NavigationKeys::Hidden:
        break;
      case NavigationKeys::StudyCard:
        secondKey = tr(STR_FLASHCARD_FLIP);
        break;
      case NavigationKeys::QuizAnswer:
        secondKey = tr(STR_FLASHCARD_QUESTION_KEY);
        break;
    }
    GUI.drawButtonHints(renderer, tr(STR_BACK), secondKey,
                        lessonHasPrevious ? tr(STR_FLASHCARD_PREV_KEY) : "",
                        lessonHasNext ? tr(STR_FLASHCARD_NEXT_KEY) : "");
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
