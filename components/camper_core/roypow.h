// roypow.h - understands the Bluetooth messages of RoyPow and PowerUrus batteries.
//
// Used by: camper_roypow, which makes the connection.
//
// The maker publishes no description. The layout was found by the project aiobmsble
// (https://github.com/patman15/aiobmsble, Apache-2.0, roypow_bms.py); this is our own code.
// TODO(survey): compare all values with the RoyPow fish app on the real battery.
//
// A message is: EA D1 01, length, FF, page, data..., check byte, F5. Length counts from
// the FF up to and including the F5. The check byte is the XOR from the length onwards.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace camper {

/// State codes on top of those of Victron, see state_text().
enum class BatteryState : int { RESTING = 1000, CHARGING = 1001, IN_USE = 1002, OUTPUT_OFF = 1003, WARNING = 1004 };

struct RoypowValues {
  // From page 3
  double current = 0;       // A, positive = charging
  double temperature = 0;   // hottest sensor, degrees Celsius
  bool has_temperature = false;
  bool warning = false;     // any fault bit; their meaning is not known
  bool output_on = true;    // the battery lets current out
  // From page 4
  double level = 0;         // %
  double voltage = 0;       // V
  double remaining_ah = 0;
  double hours_left = 0;
  bool has_hours_left = false;  // not while charging

  double power() const { return voltage * current; }  // W, positive = charging
  BatteryState state() const;
};

class RoypowReader {
 public:
  /// Pages to ask for, in this order.
  static constexpr std::array<uint8_t, 2> PAGES = {3, 4};

  /// The message that asks for a page.
  static std::vector<uint8_t> question(uint8_t page);

  /// Forget everything, before a new round of questions.
  void reset() { *this = {}; }
  /// Add one received Bluetooth packet; a message may be spread over several.
  void receive(std::span<const uint8_t> packet);
  /// True once a valid answer for this page has arrived.
  bool has(uint8_t page) const { return page < 8 && (seen_ >> page & 1) != 0; }
  bool complete() const { return has(3) && has(4); }
  const RoypowValues &values() const { return values_; }

 private:
  void decode_();
  std::vector<uint8_t> message_;
  uint8_t seen_ = 0;
  RoypowValues values_;
};

}  // namespace camper
