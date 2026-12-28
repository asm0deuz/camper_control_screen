// alarms.h - decides which warnings are active.
//
// Used by: camper_io (buzzer, phone) and the pages (names).
#pragma once

#include <cstdint>

#include "power.h"
#include "probe_registry.h"
#include "settings.h"

namespace camper {

/// Bit numbers in the alarm mask. The phone uses them too: append only.
enum class Alarm : uint8_t { LOW_BATTERY = 0, WASTE_FULL = 1, LOW_GAS = 2, FROST = 3, COUNT };

inline const char *alarm_name(Alarm a) {
  switch (a) {
    case Alarm::LOW_BATTERY: return "Leisure battery low";
    case Alarm::WASTE_FULL: return "Waste water tank full";
    case Alarm::LOW_GAS: return "Gas low";
    case Alarm::FROST: return "Frost outside";
    default: return "";
  }
}

inline constexpr uint16_t alarm_bit(Alarm a) { return static_cast<uint16_t>(1u << static_cast<uint8_t>(a)); }

/// Judge the leisure battery: by its own level in %, or else by its voltage.
///
/// If the level is expected but missing, a low voltage still counts as low, but a good
/// voltage proves nothing: that of a lithium battery is fine until it is nearly empty.
inline BatteryCheck check_battery(const ProbeRegistry &registry, const Settings &settings, uint32_t now_ms) {
  constexpr double RECOVER_PERCENT = 5, RECOVER_V = 0.3;
  auto judge = [](double value, double limit, double recover) {
    return value < limit ? BatteryCheck::LOW : value < limit + recover ? BatteryCheck::BETWEEN : BatteryCheck::GOOD;
  };
  const Reading level = registry.read_role(Role::BATTERY_LEVEL, now_ms);
  if (level.status == Status::OK)
    return judge(level.value, settings.get(SettingId::LOW_BATTERY_PERCENT), RECOVER_PERCENT);
  const Reading volts = registry.read_role(Role::LEISURE_VOLTAGE, now_ms);
  if (volts.status != Status::OK) return BatteryCheck::UNKNOWN;
  const BatteryCheck check = judge(volts.value, settings.get(SettingId::LOW_BATTERY_MV) / 1000.0, RECOVER_V);
  return registry.has_role(Role::BATTERY_LEVEL) && check != BatteryCheck::LOW ? BatteryCheck::UNKNOWN : check;
}

/// Calculates the alarm mask. Works by role, so disabled probes raise nothing. A
/// faulty or stale value keeps the alarm as it was: a lost sensor is no all-clear.
class AlarmMonitor {
 public:
  static constexpr double FROST_C = 2.0;        // warn a little before water freezes
  static constexpr double FROST_CLEAR_C = 3.5;  // margins below stop flickering
  static constexpr double GAS_CLEAR_PERCENT = 3.0;
  // The probe only knows steps of 25 %. Water that moves while driving may show 75 % for a
  // moment, so the warning stays until the tank is clearly emptier.
  static constexpr double WASTE_FULL_PERCENT = 95.0, WASTE_CLEAR_PERCENT = 60.0;

  uint16_t update(const ProbeRegistry &registry, const Settings &settings, uint32_t now_ms) {
    const BatteryCheck battery = check_battery(registry, settings, now_ms);
    if (battery == BatteryCheck::LOW) {
      set_(Alarm::LOW_BATTERY, true);
    } else if (battery == BatteryCheck::GOOD ||
               !(registry.has_role(Role::LEISURE_VOLTAGE) || registry.has_role(Role::BATTERY_LEVEL))) {
      set_(Alarm::LOW_BATTERY, false);
    }

    check_(registry, Role::WASTE_LEVEL, Alarm::WASTE_FULL, now_ms,
           [](double v, bool on) { return v > (on ? WASTE_CLEAR_PERCENT : WASTE_FULL_PERCENT); });

    const double gas_limit = settings.get(SettingId::LOW_GAS_PERCENT);
    check_(registry, Role::GAS_LEVEL, Alarm::LOW_GAS, now_ms,
           [gas_limit](double v, bool on) { return v < gas_limit + (on ? GAS_CLEAR_PERCENT : 0); });

    if (settings.get(SettingId::FROST_WARNING)) {
      check_(registry, Role::OUTSIDE_TEMPERATURE, Alarm::FROST, now_ms,
             [](double v, bool on) { return v < (on ? FROST_CLEAR_C : FROST_C); });
    } else {
      set_(Alarm::FROST, false);
    }
    return mask_;
  }
  uint16_t mask() const { return mask_; }

 private:
  void set_(Alarm a, bool on) { mask_ = on ? mask_ | alarm_bit(a) : mask_ & ~alarm_bit(a); }

  /// Test one role with `active(value, was_on)`.
  template<typename F>
  void check_(const ProbeRegistry &registry, Role role, Alarm alarm, uint32_t now_ms, F active) {
    if (!registry.has_role(role)) return set_(alarm, false);
    const Reading r = registry.read_role(role, now_ms);
    if (r.status == Status::OK) set_(alarm, active(r.value, (mask_ & alarm_bit(alarm)) != 0));
  }
  uint16_t mask_ = 0;
};

}  // namespace camper
