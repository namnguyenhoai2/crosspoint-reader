#include "FlashcardActivity.h"

#include <ArduinoJson.h>
#include <Epub/converters/JpegToFramebufferConverter.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>

#include <algorithm>

#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr int MARGIN = 16;
constexpr int FOOTER_HEIGHT = 48;
constexpr int TEXT_LINES = 4;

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
  if (mappedInput.wasReleased(Button::Back)) {
    finish();
  } else if (mappedInput.wasReleased(Button::Up)) {
    moveCard(false);
  } else if (mappedInput.wasReleased(Button::Down)) {
    moveCard(true);
  } else if (mappedInput.wasReleased(Button::Confirm)) {
    RenderLock lock(*this);
    showingBack = !showingBack;
    lock.unlock();
    requestUpdate();
  }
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
  lock.unlock();
  requestUpdate();
}

bool FlashcardActivity::drawImage(const char* name, const int top, const int maxHeight) {
  if (maxHeight < 1 || !isRelativeImagePath(name)) return false;
  const auto path = deckPath.substr(0, deckPath.find_last_of('/') + 1) + name;
  JpegToFramebufferConverter decoder;
  ImageDimensions dimensions;
  if (!decoder.getDimensions(path, dimensions) || dimensions.width <= 0 || dimensions.height <= 0) return false;

  const auto scale = std::min({1.0f, static_cast<float>(renderer.getScreenWidth() - 2 * MARGIN) / dimensions.width,
                               static_cast<float>(maxHeight) / dimensions.height});
  const int width = std::max(1, static_cast<int>(dimensions.width * scale));
  const int height = std::max(1, static_cast<int>(dimensions.height * scale));
  RenderConfig config{(renderer.getScreenWidth() - width) / 2, top, width, height};
  config.useExactDimensions = true;
  return decoder.decodeToFramebuffer(path, renderer, config);
}

bool FlashcardActivity::drawCard() {
  HalFile file;
  if (!Storage.openFileForRead("Flashcard", deckPath, file) || !file.seekSet(offset)) return false;

  size_t length = 0;
  int byte;
  while ((byte = file.read()) >= 0 && byte != '\n') {
    if (length == MAX_LINE_BYTES || byte == 0) return false;
    line[length++] = static_cast<char>(byte);
  }
  file.close();
  line[length] = '\0';

  const char* textField = showingBack ? "back" : "front";
  const char* imageField = showingBack ? "backImage" : "frontImage";
  JsonDocument filter;
  filter[textField] = true;
  filter[imageField] = true;
  JsonDocument card;
  if (deserializeJson(card, line, length, DeserializationOption::Filter(filter))) return false;

  const char* text = card[textField] | "";
  const char* image = card[imageField] | "";
  if (!*text && !*image) return false;
  int top = MARGIN;
  if (*text) {
    const int width = renderer.getScreenWidth() - 2 * MARGIN;
    for (const auto& row : renderer.wrappedText(UI_12_FONT_ID, text, width, TEXT_LINES)) {
      renderer.drawText(UI_12_FONT_ID, MARGIN, top, row.c_str());
      top += renderer.getLineHeight(UI_12_FONT_ID);
    }
    top += MARGIN;
  }
  if (*image && !drawImage(image, top, renderer.getScreenHeight() - top - FOOTER_HEIGHT)) {
    renderer.drawText(UI_12_FONT_ID, MARGIN, top, tr(STR_FLASHCARD_IMAGE_ERROR));
  }
  return true;
}

void FlashcardActivity::render(RenderLock&&) {
  renderer.clearScreen();
  if (!drawCard()) {
    renderer.drawText(UI_12_FONT_ID, MARGIN, MARGIN, tr(STR_ERROR_GENERAL_FAILURE));
  }
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_FLASHCARD_FLIP), "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
