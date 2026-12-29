#pragma once

#include <HalStorage.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "activities/LessonRating.h"

namespace lessonProgress {
constexpr size_t RECORD_BYTES = 160;
constexpr int64_t LEARNING_DELAY = 600;
using Stage = LessonStage;
enum class Card : uint8_t { Review, New, Learning, Relearning };

struct Record {
  std::string_view key;
  size_t rating;
  int64_t dueAt;
  int64_t ratedAt = 0;
  Stage stage = Stage::Review;
  bool introduced = false;
  unsigned extraNewCards = 0;
};

class Reader {
 public:
  explicit Reader(HalFile input, HalFile fallback = {});
  // The returned key is valid until the next call. A budget counts SD reads.
  std::optional<Record> next(size_t& budget, bool includeLegacy = true);
  bool done() const { return finished; }
  bool failed() const { return readFailed; }

 private:
  HalFile file;
  HalFile fallback;
  size_t end;
  std::array<char, 256> chunk;
  std::array<char, RECORD_BYTES> line;
  size_t cursor = 0;
  size_t start = RECORD_BYTES;
  bool terminated = false;
  bool overlong = false;
  bool finished = false;
  bool readFailed = false;
  bool readingLegacy = false;
};

int64_t now();
struct StudyDay {
  int64_t start = 0;
  int64_t end = 0;
  bool contains(const int64_t time) const { return time >= start && time < end; }
};
StudyDay studyDay(int64_t time);
std::string path(const std::string& root, std::string_view bookId);
std::string legacyPath(const std::string& root, std::string_view bookId);
Record schedule(std::string_view key, size_t rating, int64_t now, Card card, bool study);
bool append(const std::string& path, const Record& record);
bool appendGrant(const std::string& path, int64_t now, unsigned amount);
}  // namespace lessonProgress
