#pragma once

#include <HalStorage.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "activities/LessonRating.h"
#include "util/StudyDailyLimits.h"

namespace lessonProgress {
constexpr size_t RECORD_BYTES = 160;
constexpr int64_t LEARNING_DELAY = 600;
using Stage = LessonStage;
enum class Card : uint8_t { Review, New, Learning, Relearning };
enum class DailyUse : uint8_t { None, New, Review };
enum class LimitField : uint8_t { DeckNew, DeckReview, Count };
constexpr uint16_t INHERIT_LIMIT = StudyDailyLimits::MAX + 1;

struct LimitChange {
  LimitField field;
  uint16_t value;
};

struct Record {
  std::string_view key;
  size_t rating;
  int64_t dueAt;
  int64_t ratedAt = 0;
  Stage stage = Stage::Review;
  DailyUse dailyUse = DailyUse::None;
  std::optional<LimitChange> grant = std::nullopt;
  std::optional<LimitChange> limit = std::nullopt;
};

class Reader {
 public:
  // A nonzero offset must be immediately after a complete journal line.
  explicit Reader(HalFile input, size_t startOffset = 0);
  // The returned key is valid until the next call. A budget counts SD reads.
  std::optional<Record> next(size_t& budget);
  bool done() const { return finished; }
  bool failed() const { return readFailed; }
  bool sawReset() const { return beforeReset; }

 private:
  HalFile file;
  const size_t startOffset;
  size_t end;
  std::array<char, 256> chunk;
  std::array<char, RECORD_BYTES> line;
  size_t cursor = 0;
  size_t start = RECORD_BYTES;
  bool terminated = false;
  bool overlong = false;
  bool finished = false;
  bool readFailed = false;
  bool beforeReset = false;
};

int64_t now();
struct StudyDay {
  int64_t start = 0;
  int64_t end = 0;
  bool contains(const int64_t time) const { return time >= start && time < end; }
};

class LimitOverrides {
 public:
  // Observe journal records from newest to oldest.
  void observe(const Record& record, StudyDay day);
  uint16_t get(LimitField field) const;
  void set(LimitChange change);
  StudyDailyLimits effective(StudyDailyLimits defaults) const;

 private:
  std::array<std::optional<uint16_t>, static_cast<size_t>(LimitField::Count)> values{};
  std::array<unsigned, static_cast<size_t>(LimitField::Count)> extras{};
};

StudyDay studyDay(int64_t time);
std::string path(const std::string& root, std::string_view bookId);
Record schedule(std::string_view key, size_t rating, int64_t now, Card card, bool study);
bool append(const std::string& path, const Record& record);
bool appendGrant(const std::string& path, int64_t now, LimitChange grant);
bool appendLimit(const std::string& path, LimitChange change);
bool resetProgress(const std::string& path);
}  // namespace lessonProgress
