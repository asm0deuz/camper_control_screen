// settings.h - every user setting, with its limits, default and "Saver" value.
//
// Used by: both nodes. The I/O node owns and saves the values; the screen shows
// them and uses the same table for labels and limits. To add a setting: append an
// id and a row in settings.cpp. The menu, limit check, storage and Modbus follow.
#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "storage.h"

namespace camper {

/// Ids are stored in flash and sent over Modbus: append new ones, never renumber.
enum class SettingId : uint8_t {
  BRIGHTNESS = 0,
  NIGHT_MODE,
  NIGHT_BRIGHTNESS,
  NIGHT_START,
  NIGHT_END,
  SCREEN_OFF_S,
  DEEP_SLEEP_MIN,
  SLEEP_ON_MAIN_OFF,
  BLE_INTERVAL_MIN,
  TANK_INTERVAL_MIN,
  GPS_PARKED_MIN,
  GPS_MOVING_MIN,
  PHONE_INTERVAL_MIN,
  LOW_BATTERY_SAVING,
  LOW_BATTERY_MV,
  PUMP_FEATURE,
  PUMP_TIMEOUT_MIN,
  SEND_LOCATION,
  TIME_ZONE,
  AUTO_UPDATE,
  FROST_WARNING,
  LOW_GAS_PERCENT,
  COUNT
};
inline constexpr size_t SETTING_COUNT = static_cast<size_t>(SettingId::COUNT);

/// Page of the Settings menu a setting appears on.
enum class SettingPage : uint8_t { POWER, FEATURES, CLOCK, UPDATES };

/// How the menu shows a value.
enum class SettingFormat : uint8_t {
  NUMBER,       // number and unit
  ON_OFF,       // switch
  CLOCK_TIME,   // minutes after midnight, shown as hh:mm
  MILLIVOLT,    // stored in mV, shown in V
  TIME_ZONE,    // index in the time zone list of local_time.h
};

/// How "Saver" and low-battery saving change a setting.
enum class SaverRule : uint8_t {
  KEEP,     // not a power setting
  AT_MOST,  // use the lower of the user's value and saver_value (0 = never counts as highest)
  AT_LEAST, // use the higher of the two
};

struct SettingInfo {
  const char *label;
  const char *unit;
  SettingPage page;
  SettingFormat format;
  int32_t default_value;
  int32_t min;
  int32_t max;
  int32_t step;                      // size of one press on + or -
  std::span<const int32_t> choices;  // if not empty: only these values are allowed
  SaverRule rule = SaverRule::KEEP;
  int32_t saver_value = 0;
};

/// Description of a setting. Works on both nodes without a Settings object.
const SettingInfo &setting_info(SettingId id);
/// True if value is allowed for this setting.
bool setting_valid(SettingId id, int32_t value);
/// Next allowed value in a direction (+1 or -1), or the same value at the limit.
int32_t setting_step(SettingId id, int32_t value, int direction);

/// Which preset the current power values match.
enum class Preset : uint8_t { NORMAL = 0, SAVER = 1, CUSTOM = 2 };

class Settings {
 public:
  explicit Settings(Storage &storage) : storage_(storage) { set_defaults_(); }

  /// Load saved values. A saved value that is no longer allowed is ignored.
  void begin();

  int32_t get(SettingId id) const { return values_[static_cast<size_t>(id)]; }
  /// Change and save a setting. False, with nothing changed, if value is not allowed.
  bool set(SettingId id, int32_t value);

  /// Value to act on now. While low-battery saving is active, power settings are
  /// limited to their Saver value, without overwriting what the user chose.
  int32_t effective(SettingId id) const;
  void set_low_battery(bool active) { low_battery_ = active; }
  bool low_battery() const { return low_battery_; }

  /// Apply Normal or Saver to the settings that affect power use. CUSTOM changes nothing.
  void apply_preset(Preset preset);
  /// Put every setting of one page back to its default.
  void restore_defaults(SettingPage page);
  Preset preset() const;

 private:
  void set_defaults_();
  Storage &storage_;
  std::array<int32_t, SETTING_COUNT> values_{};
  bool low_battery_ = false;
};

}  // namespace camper
