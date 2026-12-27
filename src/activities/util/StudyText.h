#pragma once

#include <GfxRenderer.h>
#include <WString.h>

// Shape one visible row at a time. The result counts source bytes, including the
// spaces between rows. Zero means there was no text or scratch allocation failed.
inline size_t wrapStudyRow(GfxRenderer& renderer, const char* text, const int fontId, const int width,
                           const EpdFontFamily::Style style, String& row) {
  row.remove(0);
  size_t fit = 0;
  size_t space = 0;
  while (text[fit]) {
    size_t next = fit + 1;
    while ((static_cast<unsigned char>(text[next]) & 0xC0) == 0x80) ++next;
    if (text[fit] == ' ' && fit != 0) space = fit;
    if (!row.concat(text + fit, next - fit)) return 0;
    if (fit > 0 && renderer.getTextWidth(fontId, row.c_str(), style) > width) {
      if (space != 0) fit = space;
      row.remove(fit);
      break;
    }
    fit = next;
  }
  while (text[fit] == ' ') ++fit;
  return fit;
}
