// history.cpp - see history.h.
#include "history.h"

#include <algorithm>

namespace camper {

HistoryStore::Series &HistoryStore::series_(HistoryKey key) {
  for (auto &s : all_) {
    if (s.key == key) return s;
  }
  Series s;
  s.key = key;
  all_.push_back(std::move(s));
  return all_.back();
}

// Store a point in a ring and clear the slots that were skipped.
void HistoryStore::put_(Ring &ring, Range range, uint32_t slot, const Point &point) {
  const uint32_t size = RANGES[static_cast<uint8_t>(range)].points;
  if (ring.points.empty()) ring.points.assign(size, Point{});  // memory only once it is needed
  if (ring.newest == 0) {
    ring.newest = slot;
  } else if (slot > ring.newest) {
    const uint32_t skipped = std::min(slot - ring.newest, size);
    for (uint32_t i = 0; i < skipped; i++) ring.points[(slot - i) % size] = Point{};
    ring.newest = slot;
  } else if (ring.newest - slot >= size) {
    return;  // older than the ring reaches
  }
  ring.points[slot % size] = point;
}

Point HistoryStore::finish_(const Collector &c, float scale) {
  if (c.count == 0) return {};
  return {to_steps(c.sum / c.count, scale), to_steps(c.min, scale), to_steps(c.max, scale)};
}

void HistoryStore::sample(HistoryKey key, Quantity quantity, double value, int64_t epoch) {
  Series &s = series_(key);
  s.scale = history_scale(quantity);
  for (uint8_t r = 0; r <= static_cast<uint8_t>(Range::MONTH); r++) {
    const auto range = static_cast<Range>(r);
    const auto slot = static_cast<uint32_t>(epoch / RANGES[r].step_s);
    Collector &c = s.collectors[r];
    if (slot != c.slot) {
      // A new slot starts: store the finished one. If the clock was set back, the
      // finished slot lies in the future; the ring would then refuse all new
      // points, so it is dropped together with the wrongly dated points.
      if (c.slot != 0 && slot > c.slot && c.count > 0) {
        const HistoryRecord record{key, range, c.slot, finish_(c, s.scale)};
        put_(s.rings[r], range, record.slot, record.point);
        if (on_point && range != Range::HOUR) on_point(record);
      }
      if (s.rings[r].newest > slot) s.rings[r] = Ring{};
      c = Collector{};
      c.slot = slot;
    }
    if (std::isnan(value)) continue;
    c.min = c.count ? std::min(c.min, value) : value;
    c.max = c.count ? std::max(c.max, value) : value;
    c.sum += value;
    c.count++;
  }
}

void HistoryStore::set_daily(HistoryKey key, Quantity quantity, int32_t day, double value) {
  Series &s = series_(key);
  s.scale = history_scale(quantity);
  const int16_t steps = to_steps(value, s.scale);
  const Point point{steps, steps, steps};
  const auto slot = static_cast<uint32_t>(day);
  Ring &ring = s.rings[static_cast<uint8_t>(Range::DAILY_YIELD)];
  const bool known = !ring.points.empty() && ring.newest == slot;
  if (known && ring.points[slot % ring.points.size()] == point) return;  // unchanged: spare the flash
  put_(ring, Range::DAILY_YIELD, slot, point);
  // Saved at every change, so a power cut in the evening does not lose the day.
  if (on_point) on_point({key, Range::DAILY_YIELD, slot, point});
}

void HistoryStore::restore(const HistoryRecord &record) {
  if (static_cast<uint8_t>(record.range) >= RANGE_COUNT || record.slot == 0) return;
  put_(series_(record.key).rings[static_cast<uint8_t>(record.range)], record.range, record.slot, record.point);
}

std::vector<Point> HistoryStore::read(HistoryKey key, Range range, int64_t now) const {
  const uint8_t r = static_cast<uint8_t>(range);
  const uint32_t size = RANGES[r].points;
  std::vector<Point> out(size);
  const auto now_slot = static_cast<uint32_t>(now / RANGES[r].step_s);
  for (const auto &s : all_) {
    if (s.key != key) continue;
    const Ring &ring = s.rings[r];
    for (uint32_t i = 0; i < size; i++) {
      const uint32_t slot = now_slot - (size - 1 - i);
      if (!ring.points.empty() && slot <= ring.newest && ring.newest - slot < size) out[i] = ring.points[slot % size];
    }
    const Collector &c = s.collectors[r];
    if (c.count > 0 && c.slot <= now_slot && now_slot - c.slot < size) {
      out[size - 1 - (now_slot - c.slot)] = finish_(c, s.scale);
    }
  }
  return out;
}

size_t HistoryStore::memory_bytes() const {
  size_t bytes = 0;
  for (const auto &s : all_) {
    for (const auto &ring : s.rings) bytes += ring.points.size() * sizeof(Point);
  }
  return bytes;
}

}  // namespace camper
