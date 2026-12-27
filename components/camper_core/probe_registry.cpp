// probe_registry.cpp - see probe_registry.h.
#include "probe_registry.h"

namespace camper {

bool ProbeRegistry::add(Probe *probe, bool enabled_by_default) {
  const uint8_t id = probe->info().id;
  if (id < 1 || id > 31 || find(id) >= 0 || probe->channels().size() > MAX_CHANNELS) return false;
  entries_.push_back({probe, enabled_by_default, {}});
  return true;
}

void ProbeRegistry::begin() {
  for (auto &entry : entries_) {
    const uint8_t id = entry.probe->info().id;
    if (auto saved = storage_.load(KEY_PROBE_ENABLED + id)) entry.enabled = *saved != 0;
    for (uint8_t c = 0; c < entry.probe->channels().size(); c++) {
      if (auto saved = storage_.load(KEY_PROBE_OFFSET + id * MAX_CHANNELS + c)) entry.offset[c] = *saved / 1000.0;
    }
    if (entry.enabled) entry.probe->start();
  }
}

int ProbeRegistry::find(uint8_t id) const {
  for (size_t i = 0; i < entries_.size(); i++) {
    if (entries_[i].probe->info().id == id) return static_cast<int>(i);
  }
  return -1;
}

bool ProbeRegistry::set_enabled(uint8_t id, bool enabled) {
  const int index = find(id);
  if (index < 0) return false;
  Entry &entry = entries_[index];
  if (entry.enabled == enabled) return true;  // no change: save flash wear
  entry.enabled = enabled;
  if (enabled) {
    entry.probe->start();
    entry.probe->request();  // show a value soon instead of waiting for the next round
  } else {
    entry.probe->stop();
  }
  storage_.save(KEY_PROBE_ENABLED + id, enabled ? 1 : 0);
  revision_++;
  return true;
}

bool ProbeRegistry::set_offset(uint8_t id, uint8_t channel, double offset) {
  const int index = find(id);
  if (index < 0 || std::isnan(offset)) return false;
  Entry &entry = entries_[index];
  const auto channels = entry.probe->channels();
  if (channel >= channels.size() || !can_calibrate(channels[channel].quantity)) return false;
  const auto milli = static_cast<int32_t>(std::lround(offset * 1000.0));
  entry.offset[channel] = milli / 1000.0;
  storage_.save(KEY_PROBE_OFFSET + id * MAX_CHANNELS + channel, milli);
  return true;
}

Reading ProbeRegistry::read(size_t index, uint8_t channel, uint32_t now_ms) const {
  const Entry &entry = entries_[index];
  if (!entry.enabled) return {NAN, Status::DISABLED, UINT32_MAX};
  Reading reading = entry.probe->read(channel, now_ms);
  if (channel < MAX_CHANNELS) reading.value += entry.offset[channel];  // NaN stays NaN
  return reading;
}

Reading ProbeRegistry::read_role(Role role, uint32_t now_ms) const {
  for (size_t i = 0; i < entries_.size(); i++) {
    if (!entries_[i].enabled) continue;
    const auto channels = entries_[i].probe->channels();
    for (uint8_t c = 0; c < channels.size(); c++) {
      if (channels[c].role == role) return read(i, c, now_ms);
    }
  }
  return {};
}

bool ProbeRegistry::has_role(Role role) const {
  for (const auto &entry : entries_) {
    if (!entry.enabled) continue;
    for (const auto &channel : entry.probe->channels()) {
      if (channel.role == role) return true;
    }
  }
  return false;
}

void ProbeRegistry::request_all(Transport transport) {
  for (auto &entry : entries_) {
    if (entry.enabled && entry.probe->info().transport == transport) entry.probe->request();
  }
}

bool ProbeRegistry::any_enabled(Transport transport) const {
  for (const auto &entry : entries_) {
    if (entry.enabled && entry.probe->info().transport == transport) return true;
  }
  return false;
}

}  // namespace camper
