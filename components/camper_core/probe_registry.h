// probe_registry.h - the list of all probes, with their on/off state and offsets.
//
// Used by: camper_io and the pages. Depends on: probe.h, storage.h.
#pragma once

#include <functional>
#include <vector>

#include "probe.h"
#include "storage.h"

namespace camper {

class ProbeRegistry {
 public:
  explicit ProbeRegistry(Storage &storage) : storage_(storage) {}

  /// Add a probe. Call before begin(). Returns false, without adding it, if the
  /// id is outside 1..31 or already used, or if it has too many channels.
  bool add(Probe *probe, bool enabled_by_default = true);

  /// Load the saved on/off states and offsets, then start the enabled probes.
  void begin();

  size_t size() const { return entries_.size(); }
  Probe &probe(size_t index) const { return *entries_[index].probe; }
  /// Position of the probe with this id, or -1.
  int find(uint8_t id) const;

  bool enabled(size_t index) const { return entries_[index].enabled; }
  /// Switch a probe on or off, effective at once and saved. False if id is unknown.
  bool set_enabled(uint8_t id, bool enabled);

  double offset(size_t index, uint8_t channel) const { return entries_[index].offset[channel]; }
  /// Set the calibration offset in the channel's unit, saved with 0.001 steps.
  /// False if the channel is unknown or its quantity cannot be calibrated.
  bool set_offset(uint8_t id, uint8_t channel, double offset);

  /// Reading with the offset applied. DISABLED if the probe is switched off.
  Reading read(size_t index, uint8_t channel, uint32_t now_ms) const;

  /// Reading of the first enabled probe that fills a role. NO_DATA if there is none.
  Reading read_role(Role role, uint32_t now_ms) const;
  /// True if an enabled probe fills this role.
  bool has_role(Role role) const;

  /// Ask every enabled probe of a transport for a new measurement.
  void request_all(Transport transport);
  /// True if at least one enabled probe uses this transport.
  bool any_enabled(Transport transport) const;

  /// Goes up by one at every on/off change, so the screen knows to rebuild its pages.
  uint16_t revision() const { return revision_; }

 private:
  struct Entry {
    Probe *probe;
    bool enabled;
    std::array<double, MAX_CHANNELS> offset{};
  };
  Storage &storage_;
  std::vector<Entry> entries_;
  uint16_t revision_ = 1;
};

}  // namespace camper
