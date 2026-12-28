// storage.h - small key/value memory that survives a power cut.
//
// Used by: ProbeRegistry and Settings. The real version writes to
// ESP32 flash (camper_io), the tests use a map in RAM.
#pragma once

#include <cstdint>
#include <optional>

namespace camper {

class Storage {
 public:
  virtual ~Storage() = default;
  /// Value stored under key, or nothing if it was never saved.
  virtual std::optional<int32_t> load(uint32_t key) = 0;
  /// Store value under key. May block for a few ms while flash is written.
  virtual void save(uint32_t key, int32_t value) = 0;
};

// Key ranges, so that no two users of the storage overlap. Never change these:
// a changed key means the user's settings are lost at the next update.
inline constexpr uint32_t KEY_PROBE_ENABLED = 0x1000;  // + probe id
inline constexpr uint32_t KEY_PROBE_OFFSET = 0x2000;   // + probe id * 8 + channel
inline constexpr uint32_t KEY_SETTING = 0x3000;        // + setting id
inline constexpr uint32_t KEY_WIFI = 0x4000;           // name and password, see camper_wifi

}  // namespace camper
