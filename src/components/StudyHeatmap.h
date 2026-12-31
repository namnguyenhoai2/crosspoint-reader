#pragma once

#include <GfxRenderer.h>
#include <Icon.h>

#include <algorithm>

namespace studyHeatmap {
inline void drawIcon(GfxRenderer& renderer, const freeink::Icon& icon, const int x, const int y) {
  const int stride = (icon.w + 7) / 8;
  for (int row = 0; row < icon.h; ++row) {
    for (int col = 0; col < icon.w; ++col) {
      if ((icon.bits[row * stride + col / 8] & (0x80 >> (col % 8))) == 0) renderer.drawPixel(x + col, y + row, true);
    }
  }
}

inline int level(const unsigned ratings) {
  return ratings >= 31 ? 4 : ratings >= 16 ? 3 : ratings >= 6 ? 2 : ratings > 0 ? 1 : 0;
}

inline void drawCell(GfxRenderer& renderer, const int x, const int y, const int size, const int level,
                     const bool today) {
  const int border = today ? 2 : 1;
  renderer.drawRoundedRect(x, y, size, size, border, 3, true);
  const int inner = size - 2 * border;
  if (inner <= 0 || level == 0) return;
  if (level == 4) {
    renderer.fillRect(x + border, y + border, inner, inner, true);
    return;
  }
  constexpr int stripePeriod = 6;
  constexpr int stripeWidths[] = {1, 2, 4};
  for (int row = 0; row < inner; ++row) {
    const int phase = row % stripePeriod;
    for (int stripe = phase - stripePeriod; stripe < inner; stripe += stripePeriod) {
      const int start = std::max(0, stripe);
      const int end = std::min(inner, stripe + stripeWidths[level - 1]);
      if (start < end) renderer.fillRect(x + border + start, y + border + row, end - start, 1, true);
    }
  }
}
}  // namespace studyHeatmap
