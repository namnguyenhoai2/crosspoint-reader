#pragma once

#include <cstdint>

enum class LessonStage : uint8_t { Review, Learning, Relearning };

struct LessonRating {
  int64_t dueAt;
  LessonStage stage;
};
