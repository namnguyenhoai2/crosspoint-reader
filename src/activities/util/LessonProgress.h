#pragma once

#include <HalStorage.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lessonProgress {
constexpr size_t RECORD_BYTES = 128;

struct Record {
  std::string_view key;
  size_t rating;
  int64_t dueAt;
};

class Reader {
 public:
  explicit Reader(HalFile input);
  // The returned key is valid until the next call. A budget counts SD reads.
  std::optional<Record> next(size_t& budget);
  bool done() const { return finished; }
  bool failed() const { return readFailed; }

 private:
  HalFile file;
  size_t end;
  std::array<char, 256> chunk;
  std::array<char, RECORD_BYTES> line;
  size_t cursor = 0;
  size_t start = RECORD_BYTES;
  bool terminated = false;
  bool overlong = false;
  bool finished = false;
  bool readFailed = false;
};

int64_t now();
std::string path(const std::string& root, std::string_view bookId);
std::optional<Record> parse(std::string_view line);
bool append(const std::string& path, const std::string& key, size_t rating, int64_t now);
}  // namespace lessonProgress
