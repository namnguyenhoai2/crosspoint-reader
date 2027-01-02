#pragma once

#include <GfxRenderer.h>

inline void drawStudyClock(GfxRenderer& renderer, const int x, const int y, const int size) {
  const int centerX = x + size / 2;
  const int centerY = y + size / 2;
  renderer.drawRoundedRect(x, y, size, size, 1, size / 2, true);
  renderer.drawLine(centerX, centerY, centerX, centerY - size / 4);
  renderer.drawLine(centerX, centerY, centerX + size / 5, centerY);
}
