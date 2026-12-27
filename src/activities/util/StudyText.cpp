#include "StudyText.h"

#include <Utf8.h>

#include <algorithm>

#include "fontIds.h"

namespace {
using Style = EpdFontFamily::Style;
constexpr Style EMPHASIS[] = {EpdFontFamily::REGULAR, EpdFontFamily::ITALIC, EpdFontFamily::BOLD,
                              EpdFontFamily::BOLD_ITALIC};

#ifdef OMIT_FONTS
constexpr int ITALIC_FONT = NOTOSANS_14_FONT_ID;
#else
constexpr int ITALIC_FONT = NOTOSANS_12_FONT_ID;
#endif

int runFont(const int fontId, const Style style) {
  return fontId == UI_12_FONT_ID && (style == EpdFontFamily::ITALIC || style == EpdFontFamily::BOLD_ITALIC)
             ? ITALIC_FONT
             : fontId;
}

bool wordCharacter(std::string_view text, size_t offset) {
  if (offset == text.size()) return false;
  while (offset > 0 && (static_cast<unsigned char>(text[offset]) & 0xC0) == 0x80) --offset;
  const auto prefix = text.substr(offset, 4);
  unsigned char bytes[5]{};
  std::copy(prefix.begin(), prefix.end(), bytes);
  const unsigned char* next = bytes;
  const auto cp = utf8NextCodepoint(&next);
  if (cp < 0x80) return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9');
  // Treat common Unicode quote and punctuation blocks as boundaries.
  return cp != 0xA0 && cp != 0xAB && cp != 0xBB && !(cp >= 0x2000 && cp <= 0x206F) &&
         !(cp >= 0x3000 && cp <= 0x303F);
}

bool whitespace(const char byte) { return byte == ' ' || byte == '\t' || byte == '\r' || byte == '\n'; }

bool canOpen(std::string_view text, const size_t offset, const size_t after, const char marker) {
  return after < text.size() && !whitespace(text[after]) &&
         (marker != '_' || offset == 0 || !wordCharacter(text, offset - 1));
}

size_t findClosing(std::string_view text, const size_t start, const size_t count, const char marker) {
  for (size_t offset = text.find(marker, start); offset != text.npos; offset = text.find(marker, offset)) {
    const auto end = text.find_first_not_of(marker, offset);
    const size_t after = end == text.npos ? text.size() : end;
    if (offset > start && after - offset == count && !whitespace(text[offset - 1]) &&
        (marker != '_' || !wordCharacter(text, after))) {
      return offset;
    }
    // A new opener of the same size starts a fresh span.
    if (after - offset == count && canOpen(text, offset, after, marker)) {
      break;
    }
    offset = after;
  }
  return text.npos;
}

void skipMarkers(std::string_view text, StudyTextCursor& cursor) {
  if (cursor.mode == StudyTextMode::Literal) return;
  if (cursor.offset == cursor.closing) {
    cursor.offset = std::min(text.size(), cursor.offset + cursor.markers);
    cursor.closing = text.npos;
    cursor.markers = 0;
  }
  if (cursor.closing != text.npos || cursor.offset < cursor.literalEnd || cursor.offset == text.size()) return;
  const char marker = text[cursor.offset];
  if (marker != '*' && marker != '_') return;

  const auto end = text.find_first_not_of(marker, cursor.offset);
  const auto after = end == text.npos ? text.size() : end;
  const auto count = after - cursor.offset;
  cursor.literalEnd = after;
  if (count > 3 || !canOpen(text, cursor.offset, after, marker)) return;
  const auto closing = findClosing(text, after, count, marker);
  if (closing == text.npos) return;
  cursor.offset = after;
  cursor.closing = closing;
  cursor.markers = static_cast<uint8_t>(count);
}

Style styleAt(const StudyTextCursor& cursor, const Style base) {
  if (base == EpdFontFamily::BOLD && cursor.markers == 1) return EpdFontFamily::BOLD_ITALIC;
  return cursor.markers == 0 ? base : EMPHASIS[cursor.markers];
}

size_t nextCharacter(std::string_view text, size_t offset) {
  do {
    ++offset;
  } while (offset < text.size() && (static_cast<unsigned char>(text[offset]) & 0xC0) == 0x80);
  return offset;
}
}  // namespace

int studyAscender(GfxRenderer& renderer, const int fontId, const StudyTextMode mode) {
  const int base = renderer.getFontAscenderSize(fontId);
  if (mode == StudyTextMode::Literal || fontId != UI_12_FONT_ID) return base;
  return std::max(base, renderer.getFontAscenderSize(ITALIC_FONT));
}

int studyLineHeight(GfxRenderer& renderer, const int fontId, const StudyTextMode mode) {
  const int base = renderer.getLineHeight(fontId);
  if (mode == StudyTextMode::Literal || fontId != UI_12_FONT_ID) return base;
  const int baseAscender = renderer.getFontAscenderSize(fontId);
  const int italicAscender = renderer.getFontAscenderSize(ITALIC_FONT);
  return std::max(baseAscender, italicAscender) +
         std::max(base - baseAscender, renderer.getLineHeight(ITALIC_FONT) - italicAscender);
}
bool wrapStudyRow(GfxRenderer& renderer, std::string_view text, const int fontId, const int width,
                  const Style baseStyle, StudyTextCursor& cursor, String& scratch, StudyTextRow& row) {
  scratch.remove(0);
  Style style = baseStyle;
  int precedingWidth = 0;
  int runWidth = 0;
  StudyTextCursor breakAt;
  StudyTextRow whitespaceBreak;
  row = {cursor.offset, 0};
  bool hasText = false;
  while (cursor.offset < text.size()) {
    auto next = cursor;
    skipMarkers(text, next);
    if (next.offset == text.size()) {
      cursor = next;
      break;
    }
    const auto nextStyle = styleAt(next, baseStyle);
    if (nextStyle != style) {
      precedingWidth += runWidth;
      scratch.remove(0);
      style = nextStyle;
    }
    if (hasText && text[next.offset] == ' ' && (next.offset == 0 || text[next.offset - 1] != ' ')) {
      breakAt = next;
      whitespaceBreak = row;
    }
    const auto end = nextCharacter(text, next.offset);
    if (!scratch.concat(text.data() + next.offset, end - next.offset)) return false;
    runWidth = renderer.getTextAdvanceX(runFont(fontId, style), scratch.c_str(), style);
    if (hasText && precedingWidth + runWidth > width) {
      if (whitespaceBreak.end != 0) {
        cursor = breakAt;
        row = whitespaceBreak;
      }
      break;
    }
    next.offset = end;
    cursor = next;
    row = {end, precedingWidth + runWidth};
    hasText = true;
  }
  while (cursor.offset < text.size() && text[cursor.offset] == ' ') ++cursor.offset;
  skipMarkers(text, cursor);
  return true;
}

bool drawStudyRow(GfxRenderer& renderer, std::string_view text, const int fontId, int x, const int y,
                  const Style baseStyle, StudyTextCursor cursor, String& scratch, const StudyTextRow row) {
  const int baseline = y + studyAscender(renderer, fontId, cursor.mode);
  const auto drawRun = [&](const int face, const Style style) {
    renderer.drawText(face, x, baseline - renderer.getFontAscenderSize(face), scratch.c_str(), true, style);
  };
  auto style = baseStyle;
  scratch.remove(0);
  while (cursor.offset < row.end) {
    skipMarkers(text, cursor);
    if (cursor.offset >= row.end) break;
    const auto nextStyle = styleAt(cursor, baseStyle);
    if (nextStyle != style && !scratch.isEmpty()) {
      const int face = runFont(fontId, style);
      drawRun(face, style);
      x += renderer.getTextAdvanceX(face, scratch.c_str(), style);
      scratch.remove(0);
    }
    style = nextStyle;
    const auto end = nextCharacter(text, cursor.offset);
    if (!scratch.concat(text.data() + cursor.offset, end - cursor.offset)) return false;
    cursor.offset = end;
  }
  if (!scratch.isEmpty()) drawRun(runFont(fontId, style), style);
  return true;
}
