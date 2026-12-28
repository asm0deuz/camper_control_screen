// history.h - stores graph data for the last hour, day, week and month.
//
// Used by: camper_io (stores) and the graph page (reads).
//
// Every channel has one ring buffer per range. A point belongs to a "slot": the
// time divided by the length of the range's step. A ring only holds the newest
// slots, so its size never grows. Missing slots are gaps, never zeros.
#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

#include "probe.h"

namespace camper {

/// Ranges of a graph. Stored in flash: never renumber.
enum class Range : uint8_t { HOUR = 0, DAY = 1, WEEK = 2, MONTH = 3, DAILY_YIELD = 4, COUNT };

struct RangeInfo {
  const char *name;
  uint32_t step_s;  // seconds per point
  uint16_t points;
};

inline constexpr RangeInfo RANGES[] = {
    {"Hour", 60, 60},         // 1 min
    {"Day", 600, 144},        // 10 min
    {"Week", 3600, 168},      // 1 h
    {"Month", 14400, 186},    // 4 h, 31 days
    {"Per day", 86400, 31},   // solar production; its slots are local days
};
inline constexpr uint8_t RANGE_COUNT = static_cast<uint8_t>(Range::COUNT);
inline constexpr uint16_t MAX_POINTS = 186;

/// Value of a missing point.
inline constexpr int16_t GAP = INT16_MIN;

/// One point of a graph, scaled to 16 bits (see history_scale).
struct Point {
  int16_t avg = GAP;
  int16_t min = GAP;
  int16_t max = GAP;
  bool operator==(const Point &) const = default;
};

/// Units per step of the 16 bit storage: 0.01 V, 0.1 degree, 1 W and so on. Chosen
/// so that the highest value to expect (230 V, 3000 W) still fits in 32767 steps.
inline float history_scale(Quantity q) {
  switch (q) {
    case Quantity::VOLTAGE:
    case Quantity::ENERGY: return 0.01f;
    case Quantity::CURRENT:
    case Quantity::TEMPERATURE:
    case Quantity::LEVEL:
    case Quantity::SPEED:
    case Quantity::CHARGE:
    case Quantity::DURATION: return 0.1f;
    default: return 1.0f;
  }
}

/// Convert to storage steps, limited to the 16 bit range. NaN becomes a GAP.
inline int16_t to_steps(double value, float scale) {
  if (std::isnan(value)) return GAP;
  return static_cast<int16_t>(std::lround(std::fmin(std::fmax(value / scale, -32767.0), 32767.0)));
}

/// Identifies a channel: probe id (1..31) and channel number (0..7).
using HistoryKey = uint8_t;
inline constexpr HistoryKey history_key(uint8_t probe_id, uint8_t channel) {
  return static_cast<HistoryKey>(probe_id << 3 | (channel & 7));
}

/// A finished point, on its way to flash or back.
struct HistoryRecord {
  HistoryKey key;
  Range range;
  uint32_t slot;
  Point point;
  bool operator==(const HistoryRecord &) const = default;
};

/// Turns the MPPT's "yield today" counter into one value per calendar day.
///
/// The MPPT resets its counter when the sun comes up, not at midnight. Until then
/// it still shows yesterday's total, which must not be counted for the new day.
class DailyYield {
 public:
  /// day: local day number. Returns the production of that day so far, in the same
  /// unit, or 0 while the counter still shows the day before.
  double update(int32_t day, double counter) {
    if (day != day_) {
      waiting_ = day_ != NO_DAY;  // right after a start there is no old value to skip
      carry_ = last_;
      best_ = 0;
      day_ = day;
    }
    last_ = counter;
    // Any other value means the MPPT started its new day.
    if (waiting_ && std::fabs(counter - carry_) > 0.001) waiting_ = false;
    if (!waiting_ && counter > best_) best_ = counter;
    return best_;
  }

 private:
  static constexpr int32_t NO_DAY = INT32_MIN;
  int32_t day_ = NO_DAY;
  double last_ = 0, carry_ = 0, best_ = 0;
  bool waiting_ = false;
};

class HistoryStore {
 public:
  /// Called with every finished point except those of the hour range, which are not
  /// worth the flash wear.
  std::function<void(const HistoryRecord &)> on_point;

  /// Add one measurement to all four ranges. epoch: valid UTC time in seconds.
  /// value: NaN if there was none. Call about once a minute per channel.
  void sample(HistoryKey key, Quantity quantity, double value, int64_t epoch);

  /// Set a day's solar production. day: local day number.
  void set_daily(HistoryKey key, Quantity quantity, int32_t day, double value);

  /// Put back a point read from flash. Points may arrive in any order.
  void restore(const HistoryRecord &record);

  /// Copy a range, oldest point first. now: used to show gaps up to this moment.
  /// Always returns exactly RANGES[range].points points. For DAILY_YIELD, now must be
  /// local time, because its slots are local days.
  /// The point still being filled is included, so a graph reaches "now".
  std::vector<Point> read(HistoryKey key, Range range, int64_t now) const;

  /// Memory used by the points, in bytes.
  size_t memory_bytes() const;

 private:
  struct Ring {
    std::vector<Point> points;
    uint32_t newest = 0;  // slot of the newest point, 0 = empty
  };
  /// Collects measurements until a slot is complete.
  struct Collector {
    uint32_t slot = 0;
    double sum = 0;
    double min = 0, max = 0;
    uint32_t count = 0;
  };
  struct Series {
    HistoryKey key;
    float scale = 1;
    Ring rings[RANGE_COUNT];
    Collector collectors[RANGE_COUNT];
  };

  Series &series_(HistoryKey key);
  static void put_(Ring &ring, Range range, uint32_t slot, const Point &point);
  static Point finish_(const Collector &collector, float scale);
  std::vector<Series> all_;
};

}  // namespace camper
