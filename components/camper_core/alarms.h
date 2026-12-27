// alarms.h - decides which warnings are active.
//
// Used by: the I/O node (buzzer, phone) and, for the names, the screen.
#pragma once

#include <cstdint>

#include "probe_registry.h"
#include "settings.h"

namespace camper {

/// Bit numbers in the alarm mask. Sent over Modbus: append only.
enum class Alarm : uint8_t { LOW_BATTERY = 0, WASTE_FULL = 1, LOW_GAS = 2, FROST = 3, LINK_LOST = 4, COUNT };

inline const char *alarm_name(Alarm a) {
  switch (a) {
    case Alarm::LOW_BATTERY: return "Leisure battery low";
    case Alarm::WASTE_FULL: return "Waste water tank full";
    case Alarm::LOW_GAS: return "Gas low";
    case Alarm::FROST: return "Frost outside";
    case Alarm::LINK_LOST: return "No connection to the I/O board";
    default: return "";
  }
}

inline constexpr uint16_t alarm_bit(Alarm a) { return static_cast<uint16_t>(1u << static_cast<uint8_t>(a)); }

/// Calculates the alarm mask. Works by role, so disabled probes raise nothing. A
/// faulty or stale value keeps the alarm as it was: a lost sensor is no all-clear.
class AlarmMonitor {
 public:
  static constexpr double FROST_C = 2.0;        // warn a little before water freezes
  static constexpr double FROST_CLEAR_C = 3.5;  // margins below stop flickering
  static constexpr double GAS_CLEAR_PERCENT = 3.0;

  uint16_t update(const ProbeRegistry &registry, const Settings &settings, bool battery_low, uint32_t now_ms) {
    set_(Alarm::LOW_BATTERY, battery_low && registry.has_role(Role::LEISURE_VOLTAGE));

    check_(registry, Role::WASTE_FULL, Alarm::WASTE_FULL, now_ms, [](double v, bool) { return v >= 0.5; });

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
