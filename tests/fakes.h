// fakes.h - stand-ins for flash, storage and probes, shared by all tests.
#pragma once

#include <cstring>
#include <map>
#include <vector>

#include "flash_log.h"
#include "probe.h"
#include "storage.h"

namespace camper {

/// Storage in RAM. Reusing the same object simulates a restart.
class FakeStorage : public Storage {
 public:
  std::optional<int32_t> load(uint32_t key) override {
    auto it = data.find(key);
    return it == data.end() ? std::nullopt : std::optional<int32_t>(it->second);
  }
  void save(uint32_t key, int32_t value) override {
    data[key] = value;
    writes++;
  }
  std::map<uint32_t, int32_t> data;
  int writes = 0;
};

/// Flash in RAM that behaves like the real thing: writing can only clear bits, and
/// the power can fail after a given number of bytes.
class FakeFlash : public FlashArea {
 public:
  explicit FakeFlash(uint32_t sectors) : data(sectors * FlashLog::SECTOR_SIZE, 0xFF), erases(sectors, 0) {}
  uint32_t size() const override { return static_cast<uint32_t>(data.size()); }
  bool read(uint32_t address, void *out, uint32_t length) override {
    std::memcpy(out, &data[address], length);
    return true;
  }
  bool write(uint32_t address, const void *in, uint32_t length) override {
    for (uint32_t i = 0; i < length; i++) {
      if (bytes_until_failure == 0) return false;
      if (bytes_until_failure > 0) bytes_until_failure--;
      data[address + i] &= static_cast<const uint8_t *>(in)[i];
    }
    return true;
  }
  bool erase_sector(uint32_t address) override {
    if (bytes_until_failure == 0) return false;
    std::memset(&data[address], 0xFF, FlashLog::SECTOR_SIZE);
    erases[address / FlashLog::SECTOR_SIZE]++;
    return true;
  }
  std::vector<uint8_t> data;
  std::vector<int> erases;
  int64_t bytes_until_failure = -1;  // -1 = power never fails
};

inline constexpr Channel BATTERY_CHANNELS[] = {
    {"Voltage", Quantity::VOLTAGE, Role::LEISURE_VOLTAGE, 0, 20, true}};
inline constexpr Channel SOLAR_CHANNELS[] = {
    {"Power", Quantity::POWER, Role::SOLAR_POWER, 0, 5000, true},
    {"Yield", Quantity::ENERGY, Role::SOLAR_YIELD_TODAY, 0, 100}};
inline constexpr Channel GPS_CHANNELS[] = {
    {"Latitude", Quantity::LATITUDE, Role::POSITION_LATITUDE, -90, 90, false, false},
    {"Longitude", Quantity::LONGITUDE, Role::POSITION_LONGITUDE, -180, 180, false, false}};
inline constexpr Channel WASTE_CHANNELS[] = {{"Waste water", Quantity::LEVEL, Role::WASTE_LEVEL, 0, 100, true}};
inline constexpr Channel GAS_CHANNELS[] = {{"Level", Quantity::LEVEL, Role::GAS_LEVEL, 0, 100, true}};
inline constexpr Channel OUTSIDE_CHANNELS[] = {
    {"Outside", Quantity::TEMPERATURE, Role::OUTSIDE_TEMPERATURE, -50, 80, true}};

/// A complete little camper.
struct FakeCamper {
  ValueProbe battery{{1, "Leisure battery"}, BATTERY_CHANNELS};
  ValueProbe solar{{2, "Solar", Transport::BLUETOOTH}, SOLAR_CHANNELS};
  ValueProbe gps{{3, "GPS"}, GPS_CHANNELS};
  ValueProbe waste{{4, "Waste water"}, WASTE_CHANNELS};
  ValueProbe gas{{5, "Gas", Transport::BLUETOOTH}, GAS_CHANNELS};
  ValueProbe outside{{6, "Temperature"}, OUTSIDE_CHANNELS};
  std::vector<Probe *> all() { return {&battery, &solar, &gps, &waste, &gas, &outside}; }
};

}  // namespace camper
