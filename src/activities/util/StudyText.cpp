#include "StudyText.h"

#include <Utf8.h>

#include <algorithm>

#include "fontIds.h"

namespace {
using Style = EpdFontFamily::Style;

struct RunStyle {
  Style font;
  bool strike;
  bool code = false;
  bool underline = false;
  bool operator!=(const RunStyle& other) const {
    return font != other.font || strike != other.strike || code != other.code || underline != other.underline;
  }
};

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

size_t markerRunEnd(const std::string_view text, const size_t offset, const char marker) {
  return std::min(text.size(), text.find_first_not_of(marker, offset));
}

size_t codeClosing(const std::string_view text, const size_t start, const size_t count) {
  for (auto offset = text.find_first_of("`\n", start); offset != text.npos;
       offset = text.find_first_of("`\n", offset)) {
    if (text[offset] == '\n') return text.npos;
    const auto end = markerRunEnd(text, offset, '`');
    if (end - offset == count) return offset;
    offset = end;
  }
  return text.npos;
}

bool isAsciiPunctuation(const unsigned char byte) {
  return (byte >= '!' && byte <= '/') || (byte >= ':' && byte <= '@') || (byte >= '[' && byte <= '`') ||
         (byte >= '{' && byte <= '~');
}

size_t findHtmlToken(const std::string_view text, const size_t start, const std::string_view token) {
  for (auto offset = text.find_first_of("<`\\", start); offset != text.npos;
       offset = text.find_first_of("<`\\", offset)) {
    if (text[offset] == '\\' && offset + 1 < text.size() && isAsciiPunctuation(text[offset + 1])) {
      offset += 2;
      continue;
    }
    if (text[offset] == '`') {
      const auto end = markerRunEnd(text, offset, '`');
      const auto closing = codeClosing(text, end, end - offset);
      offset = closing == text.npos ? end : markerRunEnd(text, closing, '`');
      continue;
    }
    if (text.substr(offset).starts_with(token)) return offset;
    ++offset;
  }
  return text.npos;
}

bool canOpen(std::string_view text, const size_t offset, const size_t after, const char marker) {
  return after < text.size() && !whitespace(text[after]) &&
         (marker != '_' || offset == 0 || !wordCharacter(text, offset - 1));
}

size_t findClosing(std::string_view text, const size_t start, const size_t count, const char marker) {
  const char delimiters[] = {marker, '`', '\0'};
  for (size_t offset = text.find_first_of(delimiters, start); offset != text.npos;
       offset = text.find_first_of(delimiters, offset)) {
    size_t backslash = offset;
    while (backslash > start && text[backslash - 1] == '\\') --backslash;
    if ((offset - backslash) % 2 != 0) {
      ++offset;
      continue;
    }
    if (text[offset] == '`') {
      const auto end = markerRunEnd(text, offset, '`');
      const auto closing = codeClosing(text, end, end - offset);
      offset = closing == text.npos ? end : markerRunEnd(text, closing, '`');
      continue;
    }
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

void skipMarker(std::string_view text, StudyTextCursor& cursor) {
  if (cursor.mode != StudyTextMode::Markdown) return;
  if (cursor.codeEnd != text.npos) {
    if (cursor.offset != cursor.codeEnd) return;
    cursor.offset = markerRunEnd(text, cursor.offset, '`');
    cursor.codeEnd = text.npos;
  }
  if (cursor.offset == cursor.closing) {
    cursor.offset = std::min(text.size(), cursor.offset + cursor.markers);
    cursor.closing = text.npos;
    cursor.markers = 0;
    cursor.strike = false;
  }
  if (cursor.offset < cursor.literalEnd || cursor.offset == text.size()) return;
  const auto tail = text.substr(cursor.offset);
  if (cursor.underline && tail.starts_with("</u>")) {
    cursor.underline = false;
    cursor.offset += 4;
    return;
  }
  if (!cursor.underline && tail.starts_with("<u>") && findHtmlToken(text, cursor.offset + 3, "</u>") != text.npos) {
    cursor.underline = true;
    cursor.offset += 3;
    return;
  }
  const char marker = text[cursor.offset];
  if (marker == '`') {
    const auto end = markerRunEnd(text, cursor.offset, marker);
    const auto closing = codeClosing(text, end, end - cursor.offset);
    cursor.literalEnd = end;
    if (closing != text.npos) {
      cursor.offset = end;
      cursor.codeEnd = closing;
    }
    return;
  }
  if (cursor.closing != text.npos) return;
  const bool strike = marker == '~';
  if (!strike && marker != '*' && marker != '_') return;

  const auto end = text.find_first_not_of(marker, cursor.offset);
  const auto after = end == text.npos ? text.size() : end;
  const auto count = after - cursor.offset;
  cursor.literalEnd = after;
  if ((strike ? count != 2 : count > 3) || !canOpen(text, cursor.offset, after, marker)) return;
  const auto closing = findClosing(text, after, count, marker);
  if (closing == text.npos) return;
  cursor.offset = after;
  cursor.closing = closing;
  cursor.markers = static_cast<uint8_t>(count);
  cursor.strike = strike;
}

void skipMarkers(const std::string_view text, StudyTextCursor& cursor) {
  size_t previous;
  do {
    previous = cursor.offset;
    skipMarker(text, cursor);
  } while (cursor.offset != previous);
}

RunStyle styleAt(const StudyTextCursor& cursor, const Style base) {
  if (cursor.codeEnd != std::string_view::npos) return {EpdFontFamily::REGULAR, false, true, true};
  if (cursor.strike || cursor.markers == 0) return {base, cursor.strike, false, cursor.underline};
  if (base == EpdFontFamily::BOLD && cursor.markers == 1) {
    return {EpdFontFamily::BOLD_ITALIC, false, false, cursor.underline};
  }
  return {EMPHASIS[cursor.markers], false, false, cursor.underline};
}

std::string_view takeCharacter(std::string_view text, StudyTextCursor& cursor) {
  if (cursor.mode == StudyTextMode::Markdown && cursor.codeEnd == text.npos && text[cursor.offset] == '\\' &&
      cursor.offset + 1 < text.size() && isAsciiPunctuation(text[cursor.offset + 1])) {
    ++cursor.offset;
  }
  const auto start = cursor.offset++;
  if (text[start] == '\t' && (cursor.mode == StudyTextMode::Code || cursor.codeEnd != text.npos)) return "    ";
  while (cursor.offset < text.size() && (static_cast<unsigned char>(text[cursor.offset]) & 0xC0) == 0x80) {
    ++cursor.offset;
  }
  return text.substr(start, cursor.offset - start);
}
}  // namespace

size_t studyHtmlCommentStart(const std::string_view text, const size_t start) {
  if (text.find("<!--", start) == text.npos) return text.npos;
  return findHtmlToken(text, start, "<!--");
}

int studyAscender(GfxRenderer& renderer, const int fontId, const StudyTextMode mode) {
  const int base = renderer.getFontAscenderSize(fontId);
  if (mode != StudyTextMode::Markdown || fontId != UI_12_FONT_ID) return base;
  return std::max(base, renderer.getFontAscenderSize(ITALIC_FONT));
}

int studyLineHeight(GfxRenderer& renderer, const int fontId, const StudyTextMode mode) {
  const int base = renderer.getLineHeight(fontId);
  if (mode != StudyTextMode::Markdown || fontId != UI_12_FONT_ID) return base;
  const int baseAscender = renderer.getFontAscenderSize(fontId);
  const int italicAscender = renderer.getFontAscenderSize(ITALIC_FONT);
  return std::max(baseAscender, italicAscender) +
         std::max(base - baseAscender, renderer.getLineHeight(ITALIC_FONT) - italicAscender);
}

bool wrapStudyRow(GfxRenderer& renderer, std::string_view text, const int fontId, const int width,
                  const Style baseStyle, StudyTextCursor& cursor, String& scratch, StudyTextRow& row) {
  scratch.remove(0);
  RunStyle style{baseStyle, false};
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
    if (text[next.offset] == '\n') {
      ++next.offset;
      cursor = next;
      break;
    }
    const auto nextStyle = styleAt(next, baseStyle);
    if (nextStyle != style) {
      precedingWidth += runWidth;
      scratch.remove(0);
      style = nextStyle;
    }
    const bool preserveSpaces = next.mode == StudyTextMode::Code || next.codeEnd != text.npos;
    if (preserveSpaces && nextStyle.code) whitespaceBreak = {};
    if (!preserveSpaces && hasText && text[next.offset] == ' ' &&
        (next.offset == 0 || text[next.offset - 1] != ' ')) {
      breakAt = next;
      whitespaceBreak = row;
    }
    const auto character = takeCharacter(text, next);
    if (!scratch.concat(character.data(), character.size())) return false;
    runWidth = renderer.getTextAdvanceX(runFont(fontId, style.font), scratch.c_str(), style.font);
    if (hasText && precedingWidth + runWidth > width) {
      if (whitespaceBreak.end != 0) {
        cursor = breakAt;
        row = whitespaceBreak;
      }
      break;
    }
    cursor = next;
    row = {cursor.offset, precedingWidth + runWidth};
    hasText = true;
  }
  if (cursor.mode != StudyTextMode::Code && cursor.codeEnd == text.npos) {
    while (cursor.offset < text.size() && text[cursor.offset] == ' ') ++cursor.offset;
  }
  skipMarkers(text, cursor);
  return true;
}

bool drawStudyRow(GfxRenderer& renderer, std::string_view text, const int fontId, int x, const int y,
                  const Style baseStyle, StudyTextCursor cursor, String& scratch, const StudyTextRow row) {
  const int baseline = y + studyAscender(renderer, fontId, cursor.mode);
  const int startX = x;
  const auto drawRun = [&](const int face, const RunStyle style, const int width) {
    const int ascender = renderer.getFontAscenderSize(face);
    renderer.drawText(face, x, baseline - ascender, scratch.c_str(), true, style.font);
    if (style.underline && width > 0) renderer.drawLine(x, baseline, x + width - 1, baseline);
    if (style.strike && width > 0) {
      int32_t advance = 0;
      int height = 0;
      if (!renderer.getCodepointMetrics(face, 'x', style.font, advance, height) || height <= 0) {
        height = ascender * 2 / 3;
      }
      const int lineY = baseline - std::max(1, height / 2);
      renderer.drawLine(x, lineY, x + width - 1, lineY);
    }
  };
  RunStyle style{baseStyle, false};
  scratch.remove(0);
  while (cursor.offset < row.end) {
    skipMarkers(text, cursor);
    if (cursor.offset >= row.end) break;
    const auto nextStyle = styleAt(cursor, baseStyle);
    if (nextStyle != style && !scratch.isEmpty()) {
      const int face = runFont(fontId, style.font);
      const int width = renderer.getTextAdvanceX(face, scratch.c_str(), style.font);
      drawRun(face, style, width);
      x += width;
      scratch.remove(0);
    }
    style = nextStyle;
    const auto character = takeCharacter(text, cursor);
    if (!scratch.concat(character.data(), character.size())) return false;
  }
  if (!scratch.isEmpty()) drawRun(runFont(fontId, style.font), style, row.width - (x - startX));
  return true;
}
