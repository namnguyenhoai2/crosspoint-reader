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
constexpr std::string_view EXTRA_KEY = "@extra";
constexpr std::string_view LIMIT_KEY = "@limit";
constexpr std::string_view RESET_KEY = "@reset";
}  // namespace

int64_t now() {
  time_t utc;
  if (halClock.utcNow(utc) && utc >= MIN_EPOCH) return utc;
  utc = time(nullptr);
  return utc >= MIN_EPOCH ? utc : 0;
}

std::string path(const std::string& root, const std::string_view bookId) {
  return root + "." + std::string(bookId) + ".lesson-progress-v4.csv";
}

StudyDay studyDay(const int64_t time) {
  const auto utc = static_cast<time_t>(time);
  tm local{};
  if (!localtime_r(&utc, &local)) return {};
  // Like Anki's default, a study day starts at 04:00 local time.
  if (local.tm_hour < 4) --local.tm_mday;
  local.tm_hour = 4;
  local.tm_min = local.tm_sec = 0;
  local.tm_isdst = -1;
  const auto start = mktime(&local);
  ++local.tm_mday;
  local.tm_isdst = -1;
  return {start, mktime(&local)};
}

void LimitOverrides::observe(const Record& record, const StudyDay day) {
  if (record.limit) {
    const auto change = *record.limit;
    auto& value = values[static_cast<size_t>(change.field)];
    if (!value) value = change.value;
  } else if (record.extraNewCards != 0 && day.contains(record.ratedAt)) {
    extraNew += std::min(record.extraNewCards, static_cast<unsigned>(StudyDailyLimits::MAX) - extraNew);
  }
}

uint16_t LimitOverrides::get(const LimitField field) const {
  return values[static_cast<size_t>(field)].value_or(INHERIT_LIMIT);
}

void LimitOverrides::set(const LimitChange change) {
  values[static_cast<size_t>(change.field)] = change.value;
}

StudyDailyLimits LimitOverrides::effective(const StudyDailyLimits defaults) const {
  const auto resolve = [this](const LimitField deck, const uint16_t fallback) {
    const auto deckValue = get(deck);
    return deckValue == INHERIT_LIMIT ? fallback : deckValue;
  };
  const auto baseNew = resolve(LimitField::DeckNew, defaults.newCards);
  return {static_cast<uint16_t>(std::min(static_cast<unsigned>(StudyDailyLimits::MAX), baseNew + extraNew)),
          resolve(LimitField::DeckReview, defaults.reviews)};
}

static std::optional<Record> parse(std::string_view line) {
  if (line.ends_with('\r')) line.remove_suffix(1);
  const auto first = line.find(',');
  if (first == std::string_view::npos || first == 0) return {};
  const auto second = line.find(',', first + 1);
  if (second == std::string_view::npos) return {};
  const auto token = line.substr(first + 1, second - first - 1);
  auto fields = line.substr(second + 1);
  const auto comma = fields.find(',');
  const auto due = fields.substr(0, comma);
  int64_t dueAt = 0;
  const auto result = std::from_chars(due.data(), due.data() + due.size(), dueAt);
  if (result.ec != std::errc{} || result.ptr != due.data() + due.size()) return {};
  const auto key = line.substr(0, first);
  if (key == LIMIT_KEY) {
    unsigned field = 0;
    const auto fieldResult = std::from_chars(token.data(), token.data() + token.size(), field);
    if (fieldResult.ec != std::errc{} || fieldResult.ptr != token.data() + token.size() ||
        field >= static_cast<unsigned>(LimitField::Count) || comma == std::string_view::npos) return {};
    const auto limitField = static_cast<LimitField>(field);
    if (dueAt != 0) return {};
    const auto rawValue = fields.substr(comma + 1);
    unsigned value = 0;
    const auto valueResult = std::from_chars(rawValue.data(), rawValue.data() + rawValue.size(), value);
    if (valueResult.ec != std::errc{} || valueResult.ptr != rawValue.data() + rawValue.size() || value > INHERIT_LIMIT)
      return {};
    return Record{.key = key, .rating = 0, .dueAt = 0, .ratedAt = dueAt,
                  .limit = LimitChange{limitField, static_cast<uint16_t>(value)}};
  }
  if (dueAt < MIN_EPOCH) return {};
  if (key == EXTRA_KEY && comma == std::string_view::npos) {
    unsigned amount = 0;
    const auto parsed = std::from_chars(token.data(), token.data() + token.size(), amount);
    if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size() || amount == 0) return {};
    return Record{key, 0, 0, dueAt, Stage::Review, DailyUse::None, amount};
  }
  if (comma == std::string_view::npos) return {};
  for (size_t rating = 0; rating < RATINGS.size(); ++rating) {
    if (RATINGS[rating] != token) continue;
    Record record{key, rating, dueAt};
    fields.remove_prefix(comma + 1);
    const auto timestampEnd = fields.find(',');
    if (timestampEnd == std::string_view::npos) return {};
    const auto timestamp = std::from_chars(fields.data(), fields.data() + timestampEnd, record.ratedAt);
    if (timestamp.ec != std::errc{} || timestamp.ptr != fields.data() + timestampEnd || record.ratedAt < MIN_EPOCH)
      return {};
    fields.remove_prefix(timestampEnd + 1);
    if (fields.size() != 3 || fields[0] < '0' || fields[0] > '2' || fields[1] != ',' ||
        fields[2] < '0' || fields[2] > '2') return {};
    record.stage = static_cast<Stage>(fields[0] - '0');
    record.dailyUse = static_cast<DailyUse>(fields[2] - '0');
    return record;
  }
  return {};
}

Reader::Reader(HalFile input) : file(std::move(input)), end(file ? file.size() : 0) {}

std::optional<Record> Reader::next(size_t& budget) {
  const auto record = [this]() -> std::optional<Record> {
    if (!terminated || overlong) return {};
    std::string_view text(line.data() + start, line.size() - start);
    if (text.ends_with('\r')) text.remove_suffix(1);
    if (text == RESET_KEY) {
      beforeReset = true;
      return {};
    }
    auto parsed = parse(text);
    if (beforeReset && parsed && !parsed->limit) return {};
    return parsed;
  };
  while (!finished) {
    if (cursor == 0) {
      if (end == 0) {
        if (const auto last = record()) {
          terminated = false;
          return last;
        }
        finished = true;
        return {};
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

Record schedule(const std::string_view key, const size_t rating, const int64_t time, const Card card,
                const bool study) {
  Stage stage = Stage::Review;
  if (study && rating != 3) {
    if (card == Card::New || (card == Card::Learning && rating < 2)) {
      stage = Stage::Learning;
    } else if (rating == 0 || (card == Card::Relearning && rating == 1)) {
      stage = Stage::Relearning;
    }
  }
  const auto delay = stage == Stage::Review ? INTERVALS[rating]
                                            : (stage == Stage::Learning && rating == 0 ? 60 : LEARNING_DELAY);
  return {key, rating, time + delay, time, stage};
}

bool append(const std::string& filename, const Record& entry) {
  const bool reset = entry.key == RESET_KEY;
  if (entry.rating >= RATINGS.size() || (!reset && !entry.limit && entry.ratedAt < MIN_EPOCH)) return false;
  auto file = Storage.open(filename.c_str(), O_RDWR | O_CREAT | O_APPEND);
  if (!file) return false;
  const auto size = file.size();
  if (size == 0) {
    constexpr char header[] = "card_id,rating,due_at,rated_at,stage,daily_use\n";
    if (file.write(header, sizeof(header) - 1) != sizeof(header) - 1) return false;
  } else {
    char tail;
    if (!file.seekSet(size - 1) || file.read(&tail, 1) != 1) return false;
    // Invalidate an interrupted row before appending a new complete row.
    if (tail != '\n' && file.write(",\n", 2) != 2) return false;
  }
  char record[RECORD_BYTES];
  int length;
  if (reset) {
    length = std::snprintf(record, sizeof(record), "%s\n", RESET_KEY.data());
  } else if (entry.limit) {
    length = std::snprintf(record, sizeof(record), "%s,%u,%lld,%u\n", LIMIT_KEY.data(),
                           static_cast<unsigned>(entry.limit->field), static_cast<long long>(entry.ratedAt),
                           static_cast<unsigned>(entry.limit->value));
  } else if (entry.extraNewCards != 0) {
    length = std::snprintf(record, sizeof(record), "%s,%u,%lld\n", EXTRA_KEY.data(), entry.extraNewCards,
                           static_cast<long long>(entry.ratedAt));
  } else {
    length = std::snprintf(record, sizeof(record), "%.*s,%s,%lld,%lld,%u,%u\n",
                           static_cast<int>(entry.key.size()), entry.key.data(), RATINGS[entry.rating].data(),
                           static_cast<long long>(entry.dueAt), static_cast<long long>(entry.ratedAt),
                           static_cast<unsigned>(entry.stage), static_cast<unsigned>(entry.dailyUse));
  }
  const bool written = length > 0 && static_cast<size_t>(length) < sizeof(record) &&
                       file.write(record, static_cast<size_t>(length)) == static_cast<size_t>(length);
  const bool closed = file.close();
  return written && closed;
}

bool appendGrant(const std::string& filename, const int64_t time, const unsigned amount) {
  return amount != 0 && append(filename, {EXTRA_KEY, 0, 0, time, Stage::Review, DailyUse::None, amount});
}

bool appendLimit(const std::string& filename, const LimitChange change) {
  if (change.value > INHERIT_LIMIT || change.field == LimitField::Count) return false;
  return append(filename, {.key = LIMIT_KEY, .rating = 0, .dueAt = 0, .limit = change});
}

bool resetProgress(const std::string& filename) {
  return append(filename, {.key = RESET_KEY, .rating = 0, .dueAt = 0});
}
}  // namespace lessonProgress
