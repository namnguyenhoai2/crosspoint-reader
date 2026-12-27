#include "LessonProgress.h"

#include <HalClock.h>
#include <HalStorage.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <ctime>
#include <utility>

namespace lessonProgress {
namespace {
constexpr int64_t MIN_EPOCH = 1577836800;
constexpr int64_t DAY = 86400;
constexpr std::array<std::string_view, 4> RATINGS = {"again", "hard", "good", "easy"};
constexpr std::array<int64_t, 4> INTERVALS = {0, DAY, 3 * DAY, 7 * DAY};
}  // namespace

int64_t now() {
  time_t utc;
  if (halClock.utcNow(utc) && utc >= MIN_EPOCH) return utc;
  utc = time(nullptr);
  return utc >= MIN_EPOCH ? utc : 0;
}

std::string path(const std::string& root, const std::string_view bookId) {
  return root + "." + std::string(bookId) + ".lesson-progress-v2.csv";
}

std::optional<Record> parse(std::string_view line) {
  if (line.ends_with('\r')) line.remove_suffix(1);
  const auto first = line.find(',');
  if (first == std::string_view::npos || first == 0) return {};
  const auto second = line.find(',', first + 1);
  if (second == std::string_view::npos) return {};
  const auto token = line.substr(first + 1, second - first - 1);
  const auto due = line.substr(second + 1);
  int64_t dueAt = 0;
  const auto result = std::from_chars(due.data(), due.data() + due.size(), dueAt);
  if (result.ec != std::errc{} || result.ptr != due.data() + due.size() || dueAt < MIN_EPOCH) return {};
  for (size_t rating = 0; rating < RATINGS.size(); ++rating) {
    if (RATINGS[rating] == token) return Record{line.substr(0, first), rating, dueAt};
  }
  return {};
}

Reader::Reader(HalFile input) : file(std::move(input)), end(file.size()) {}

std::optional<Record> Reader::next(size_t& budget) {
  const auto record = [this]() {
    return terminated && !overlong ? parse({line.data() + start, line.size() - start}) : std::nullopt;
  };
  while (!finished) {
    if (cursor == 0) {
      if (end == 0) {
        finished = true;
        return record();
      }
      if (budget == 0) return {};
      --budget;
      const auto length = std::min(end, chunk.size());
      end -= length;
      if (!file.seekSet(end) || file.read(chunk.data(), length) != static_cast<int>(length)) {
        finished = readFailed = true;
        return {};
      }
      cursor = length;
    }
    const char byte = chunk[--cursor];
    if (byte == '\n') {
      const auto result = record();
      terminated = true;
      overlong = false;
      start = line.size();
      if (result) return result;
    } else if (terminated) {
      if (start == 0) {
        overlong = true;
      } else {
        line[--start] = byte;
      }
    }
  }
  return {};
}

bool append(const std::string& filename, const std::string& key, const size_t rating, const int64_t currentTime) {
  if (rating >= RATINGS.size() || currentTime < MIN_EPOCH) return false;
  auto file = Storage.open(filename.c_str(), O_RDWR | O_CREAT | O_APPEND);
  if (!file) return false;
  const auto size = file.size();
  if (size == 0) {
    constexpr char header[] = "card_id,rating,due_at\n";
    if (file.write(header, sizeof(header) - 1) != sizeof(header) - 1) return false;
  } else {
    char tail;
    if (!file.seekSet(size - 1) || file.read(&tail, 1) != 1) return false;
    // Invalidate an interrupted row before appending a new complete row.
    if (tail != '\n' && file.write(",\n", 2) != 2) return false;
  }
  char record[RECORD_BYTES];
  const int length = std::snprintf(record, sizeof(record), "%s,%s,%lld\n", key.c_str(), RATINGS[rating].data(),
                                   static_cast<long long>(currentTime + INTERVALS[rating]));
  const bool written = length > 0 && static_cast<size_t>(length) < sizeof(record) &&
                       file.write(record, static_cast<size_t>(length)) == static_cast<size_t>(length);
  const bool closed = file.close();
  return written && closed;
}
}  // namespace lessonProgress
