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
#include "LessonProgress.h"
#include "StudyText.h"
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
constexpr unsigned long HOLD_MS = 300;
constexpr std::array<const char*, 4> ANSWER_LABELS = {"A", "B", "C", "D"};
constexpr std::array<StrId, 4> RATINGS = {StrId::STR_FLASHCARD_AGAIN, StrId::STR_FLASHCARD_HARD,
                                          StrId::STR_FLASHCARD_GOOD, StrId::STR_FLASHCARD_EASY};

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

FlashcardActivity::FlashcardActivity(GfxRenderer& renderer, MappedInputManager& input, const std::string& root,
                                     std::unique_ptr<Card> card, std::string ratingKey, const bool lessonHasPrevious,
                                     const bool lessonHasNext, const Mode mode, const lessonProgress::Card studyCard,
                                     const lessonProgress::StudyDay day)
    : Activity("Flashcard", renderer, input),
      bookRoot(root),
      card(std::move(card)),
      ratingKey(std::move(ratingKey)),
      lessonHasPrevious(lessonHasPrevious),
      lessonHasNext(lessonHasNext),
      mode(mode),
      studyCard(studyCard),
      day(day) {}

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
      const auto currentTime = mode == Mode::Practice ? 0 : lessonProgress::now();
      if (mode == Mode::Review && currentTime != 0 && !day.contains(currentTime)) {
        lock.unlock();
        setResult(ActivityResult{LessonTurn::DayChanged});
        finish();
        return;
      }
      const auto record = lessonProgress::schedule(ratingKey, rating, currentTime, studyCard, mode == Mode::Review);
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
  return lessonProgress::path(bookRoot, std::string_view(ratingKey).substr(0, ratingKey.find('/')));
}

void FlashcardActivity::startRatingSearch() {
  auto file = Storage.open(ratingLogPath().c_str());
  const auto bookId = std::string_view(ratingKey).substr(0, ratingKey.find('/'));
  auto legacy = Storage.open(lessonProgress::legacyPath(bookRoot, bookId).c_str());
  if (file && file.isDirectory()) return;
  if (legacy && legacy.isDirectory()) return;
  if (file || legacy) {
    ratingSearch = makeUniqueNoThrow<lessonProgress::Reader>(std::move(file), std::move(legacy));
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

int FlashcardActivity::drawImage(const char* name, const int centerX, const int top, const int maxWidth,
                                 const int maxHeight) {
  if (maxWidth < 1 || maxHeight < 1 || !isRelativeImagePath(name)) return 0;
  const auto path = bookRoot + name;
  JpegToFramebufferConverter decoder;
  ImageDimensions dimensions;
  if (!decoder.getDimensions(path, dimensions) || dimensions.width <= 0 || dimensions.height <= 0) return 0;

  const auto scale = std::min({1.0f, static_cast<float>(maxWidth) / dimensions.width,
                               static_cast<float>(maxHeight) / dimensions.height});
  const int width = std::max(1, static_cast<int>(dimensions.width * scale));
  const int height = std::max(1, static_cast<int>(dimensions.height * scale));
  RenderConfig config{centerX - width / 2, top, width, height};
  config.useExactDimensions = true;
  if (decoder.decodeToFramebuffer(path, renderer, config)) return height;
  renderer.fillRect(config.x, config.y, width, height, false);
  return 0;
}

bool FlashcardActivity::drawCard(const char*& rightHoldHint) {
  const auto& face = showingBack ? card->back : card->front;
  const char* text = face.text.c_str();
  const char* image = face.image.c_str();
  const auto& quiz = card->quiz;
  if (quiz) {
    rightHoldHint = showingBack ? tr(STR_FLASHCARD_HOLD_QUESTION) : tr(STR_FLASHCARD_HOLD_ANSWER);
  }
  if (!face.hasContent() && !(quiz && showingBack)) return false;

  const bool ratingFace = !quiz && showingBack;
  const bool hasRatingKeys = ratingFace && ratingStatus != RatingStatus::Saved &&
                             ratingStatus != RatingStatus::SessionOnly;
  const auto area = cardArea(renderer, true);
  int top = area.y + MARGIN;
  const int width = area.width - 2 * MARGIN;
  const int hintLineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int bottom = area.y + area.height - 2 * hintLineHeight - 2 * HINT_MARGIN;
  const int contentFont = SETTINGS.getStudyContentFontId();
  const int lineHeight = studyLineHeight(renderer, contentFont);
  if (lineHeight <= 0) return false;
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
      if (!drawStudyRow(renderer, value, fontId, x, top, style, rowStart, row, layout)) return;
      if (clipped && layout.width + ellipsisWidth <= width) {
        const int ellipsisY = top + studyAscender(renderer, fontId, mode) - renderer.getFontAscenderSize(fontId);
        renderer.drawText(fontId, x + layout.width, ellipsisY, ELLIPSIS, true, style);
      }
      top += height;
    }
  };
  const auto drawLabel = [&](const char* label, int lines) {
    drawLines(label, lines, UI_12_FONT_ID, false, EpdFontFamily::REGULAR, StudyTextMode::Literal);
  };
  const auto drawFaceImageContent = [&](const int reservedHeight) {
    if (!*image) return false;
    top += MARGIN;
    const int availableHeight = bottom - top - reservedHeight;
    const int height = drawImage(image, area.x + area.width / 2, top, width, availableHeight);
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
    if (lastRating) {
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
        *image ? std::min(MARGIN + 2 * lineHeight, availableHeight - requiredTextHeight) : 0;
    if (*image && imageSpace <= MARGIN) return false;
    const int availableLines = (availableHeight - imageSpace) / lineHeight;
    drawLines(text, std::min(TEXT_LINES, availableLines - optionCount), contentFont);
    const int optionHeight =
        std::clamp(bottom - top - MARGIN - imageSpace, optionCount * lineHeight, 2 * optionCount * lineHeight);
    const bool imageContentDrawn = drawFaceImageContent(MARGIN + optionHeight);
    top += MARGIN;
    for (size_t i = 0; i < ANSWER_LABELS.size(); ++i) {
      const int remainingOptions = optionCount - static_cast<int>(i) - 1;
      drawLines(quiz->choices[i].c_str(), std::min(2, (bottom - top) / lineHeight - remainingOptions), contentFont);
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
    bool drewMainText = false;
    const auto drawParagraphs = [&](std::string_view paragraphs) {
      while (!paragraphs.empty() && top < bottom) {
        const auto newline = paragraphs.find('\n');
        const auto paragraph = paragraphs.substr(0, newline);
        if (drewMainText) {
          top += HINT_MARGIN;
          drawLines(paragraph, TEXT_LINES, contentFont);
        } else {
          drawLines(paragraph, TEXT_LINES, STUDY_HEADING_FONT, true, EpdFontFamily::BOLD);
          drawIpa();
          drewMainText = true;
        }
        if (newline == paragraphs.npos) break;
        paragraphs.remove_prefix(newline + 1);
      }
    };

    if (!*image) top += std::max(0, (bottom - top) / 5);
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
            top += HINT_MARGIN;
            drawLines(face.example.c_str(), 3, contentFont, insert.kind == Face::InsertKind::LegacyExample);
          }
          drewExample = true;
          break;
      }
    }
    drawParagraphs(body.substr(offset));
  }
  canRate = hasRatingKeys && (*text || imageContentDrawn || !face.example.isEmpty());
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
    GUI.drawButtonHints(renderer, I18N.get(RATINGS[0]), I18N.get(RATINGS[1]), I18N.get(RATINGS[2]), I18N.get(RATINGS[3]));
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
