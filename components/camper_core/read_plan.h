// read_plan.h - decides when each probe is read.
//
// Used by: camper_io. The intervals come from Settings > Power. When somebody switches
// the display on, everything except the GPS is read at once, so that it shows current values.
#pragma once

#include <vector>

#include "probe.h"
#include "settings.h"

namespace camper {

/// Which setting tells how often a probe is read.
enum class Schedule : uint8_t { FAST, TANK, BLUETOOTH, GPS, GAS };

/// Time between two readings in ms.
uint32_t interval_ms(const Settings &settings, Schedule schedule);

class ReadPlan {
 public:
  /// A probe with the GPS schedule is never requested here: see GpsScheduler.
  void add(ValueProbe *probe, Schedule schedule) { entries_.push_back({probe, schedule}); }
  /// Call after a change of the settings: adapts the age at which values are too old.
  void apply(const Settings &settings);
  /// Read everything as soon as possible.
  void restart();
  /// Call from loop(). Requests at most one wired probe per call, so that the loop stays
  /// short. Returns true if a Bluetooth scan must start now.
  bool tick(uint32_t now_ms, bool display_on, const Settings &settings);

 private:
  struct Entry {
    ValueProbe *probe;
    Schedule schedule;
    uint32_t last_ms = 0;
    bool started = false;
  };
  bool scan_due_(uint32_t now_ms, const Settings &settings) const;

  std::vector<Entry> entries_;
  bool display_on_ = false;
  bool scanned_ = false;
  uint32_t scan_ms_ = 0;
};

}  // namespace camper
