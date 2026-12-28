#pragma once

#include <GfxRenderer.h>
#include <WString.h>

#include <cstdint>
#include <string_view>

enum class StudyTextMode : uint8_t { Literal, Markdown, Code };

struct StudyTextCursor {
  size_t offset = 0;
  size_t closing = std::string_view::npos;
  size_t literalEnd = 0;
  size_t codeEnd = std::string_view::npos;
  uint8_t markers = 0;
  bool strike = false;
  bool underline = false;
  StudyTextMode mode = StudyTextMode::Markdown;
};

struct StudyTextRow {
  size_t end = 0;
  int width = 0;
};

int studyAscender(GfxRenderer& renderer, int fontId, StudyTextMode mode);
size_t studyHtmlCommentStart(std::string_view text, size_t start);
int studyLineHeight(GfxRenderer& renderer, int fontId, StudyTextMode mode = StudyTextMode::Markdown);

bool wrapStudyRow(GfxRenderer& renderer, std::string_view text, int fontId, int width, EpdFontFamily::Style baseStyle,
                  StudyTextCursor& cursor, String& scratch, StudyTextRow& row);
bool drawStudyRow(GfxRenderer& renderer, std::string_view text, int fontId, int x, int y,
                  EpdFontFamily::Style baseStyle, StudyTextCursor cursor, String& scratch, StudyTextRow row);
