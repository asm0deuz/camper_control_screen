// sensors.h - turns raw electrical measurements into useful values.
//
// Used by: camper_io. Covers the tank probes, resistive temperature probes
// and voltage dividers. Pure functions, so every case is unit tested.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>

namespace camper {

// ---------------------------------------------------------------- tanks ---

/// Voltages seen on one contact in the tank during the two halves of a measurement, in volts.
///
/// Circuit: the common contact goes to output A. Each other contact goes to an ADC pin
/// and through a 47 kOhm resistor to output B. First A is high and B low, then
/// the reverse. The current changes direction, so the contacts do not corrode.
struct ContactSample {
  float a_high;  // A = 3.3 V, B = 0 V: about 0 V when dry, rises when wet
  float b_high;  // A = 0 V, B = 3.3 V: about 3.3 V when dry, falls when wet
};

/// True if water connects the contact to the common one. Both halves must agree, so
/// a wire that is merely shorted to plus or minus never counts as wet.
/// supply: voltage of the outputs. threshold: minimum change, in volts.
/// TODO(survey): check the 0.6 V threshold in a bucket with the real water.
inline bool contact_is_wet(const ContactSample &s, float supply = 3.3f, float threshold = 0.6f) {
  return s.a_high > threshold && s.b_high < supply - threshold;
}

/// Level in % from contacts at equal distances, lowest first, the last one at 100 %.
/// Nothing is returned for an impossible combination, such as a high contact wet while a
/// lower one is dry: a broken wire or a dirty contact.
inline std::optional<float> contacts_level(std::span<const bool> wet) {
  size_t count = 0;
  while (count < wet.size() && wet[count]) count++;
  for (size_t i = count; i < wet.size(); i++) {
    if (wet[i]) return std::nullopt;
  }
  return 100.0f * static_cast<float>(count) / static_cast<float>(wet.size());
}

/// Level in % from a probe whose voltage rises evenly with the water, 0 V = empty.
/// full: volts at 100 %. A little more is still "full". Nothing is returned for clearly
/// more: that is a broken wire, which a resistor to 3.3 V pulls up on purpose.
inline std::optional<float> tank_percent(float volts, float full) {
  constexpr float BROKEN = 1.2f;  // times full
  if (!(volts <= full * BROKEN)) return std::nullopt;  // also true for NaN
  return std::clamp(volts / full, 0.0f, 1.0f) * 100.0f;
}

// -------------------------------------------------------- resistive sensors ---

/// Resistance of a sensor in a divider: supply - fixed resistor - ADC - sensor - minus.
/// All voltages in volts, resistances in ohm. Nothing is returned for an open
/// wire (ADC near supply) or a short circuit (ADC near 0), so that a broken
/// sensor is a fault and not a believable temperature.
inline std::optional<float> sensor_resistance(float adc, float supply, float fixed_ohm) {
  if (!(supply > 0) || !(adc > 0.01f * supply) || !(adc < 0.99f * supply)) return std::nullopt;
  return fixed_ohm * adc / (supply - adc);
}

/// Temperature curve of a resistive sensor (Steinhart-Hart), calculated from three
/// measured points. This is why the survey measures the old probes at three
/// temperatures: their type does not need to be known. Works for sensors whose
/// resistance falls (NTC) or rises (PTC, KTY) with temperature.
class TemperatureCurve {
 public:
  struct Point {
    float celsius;
    float ohm;
  };

  /// Points in any order. valid() is false if two of them are the same.
  explicit TemperatureCurve(const std::array<Point, 3> &p) {
    std::array<double, 3> l, y;
    for (int i = 0; i < 3; i++) {
      if (!(p[i].ohm > 0)) return;
      l[i] = std::log(p[i].ohm);
      y[i] = 1.0 / (p[i].celsius + 273.15);
    }
    if (l[0] == l[1] || l[0] == l[2] || l[1] == l[2]) return;
    // Quadratic through the three points in (ln R, 1/T). It stays accurate between
    // the points for both falling and rising sensors.
    const double d1 = (y[1] - y[0]) / (l[1] - l[0]);
    const double d2 = (y[2] - y[1]) / (l[2] - l[1]);
    c_ = (d2 - d1) / (l[2] - l[0]);
    b_ = d1 - c_ * (l[0] + l[1]);
    a_ = y[0] - b_ * l[0] - c_ * l[0] * l[0];
    valid_ = true;
  }

  bool valid() const { return valid_; }

  /// Temperature in degrees Celsius, or NaN if the curve or the resistance is invalid.
  float celsius(float ohm) const {
    if (!valid_ || !(ohm > 0)) return NAN;
    const double l = std::log(ohm);
    const double inverse = a_ + b_ * l + c_ * l * l;
    return inverse > 0 ? static_cast<float>(1.0 / inverse - 273.15) : NAN;
  }

 private:
  double a_ = 0, b_ = 0, c_ = 0;
  bool valid_ = false;
};

// ------------------------------------------------------- voltage and current ---

/// Voltage before a divider. top/bottom: resistors to the input and to minus, in ohm.
inline float divider_input(float adc, float top_ohm, float bottom_ohm) {
  return adc * (top_ohm + bottom_ohm) / bottom_ohm;
}

/// Current through the EBL shunt in A, positive while the battery is charging.
/// battery_mv: voltage of plug pin 3 (battery side) minus pin 4 (consumer side), in mV.
/// Charging current flows from the consumer side to the battery, so the sign turns.
/// TODO(survey): shunt_mohm is unknown until measured with a clamp meter.
inline float shunt_current(float battery_mv, float shunt_mohm) {
  return shunt_mohm > 0 ? -battery_mv / shunt_mohm : NAN;
}

}  // namespace camper
