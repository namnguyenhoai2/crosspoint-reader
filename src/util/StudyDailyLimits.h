#pragma once

#include <cstdint>

struct StudyDailyLimits {
  static constexpr uint16_t MAX = 9999;
  uint16_t newCards = 20;
  uint16_t reviews = 200;
};
