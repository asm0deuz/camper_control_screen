// gps_logic.h - when to take a GPS fix and whether the camper is moving.
//
// Used by: the I/O node. The receiver sleeps between fixes to save power.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace camper {

/// Distance in metres between two positions in degrees. Flat-earth formula: well
/// within 1% for the few km that matter here.
inline double distance_m(double lat1, double lon1, double lat2, double lon2) {
  constexpr double RAD = 0.017453292519943295;
  constexpr double EARTH_M = 6371000.0;
  double dlon = lon2 - lon1;
  if (dlon > 180) dlon -= 360;
  if (dlon < -180) dlon += 360;
  const double x = dlon * RAD * std::cos((lat1 + lat2) / 2 * RAD);
  const double y = (lat2 - lat1) * RAD;
  return EARTH_M * std::sqrt(x * x + y * y);
}

/// Degrees to the whole number used on Modbus (1e-7 degree, about 1 cm).
inline int32_t degrees_to_e7(double degrees) { return static_cast<int32_t>(std::llround(degrees * 1e7)); }
inline double e7_to_degrees(int32_t e7) { return e7 / 1e7; }

/// Message that puts a u-blox receiver to sleep until it sees activity on its serial
/// input: UBX-RXM-PMREQ, version 0, "backup" and "force" flags, wake-up on RX. Any
/// byte sent to the receiver wakes it.
/// TODO(survey): confirm on the module bought that its current really drops.
inline std::array<uint8_t, 24> ubx_sleep_message() {
  std::array<uint8_t, 24> m = {
      0xB5, 0x62, 0x02, 0x41, 16, 0,  // start, class RXM, id PMREQ, length 16
      0, 0, 0, 0,                     // version 0
      0, 0, 0, 0,                     // duration 0 = until woken
      0x06, 0, 0, 0,                  // flags: backup (bit 1), force (bit 2)
      0x08, 0, 0, 0,                  // wake-up source: serial input (bit 3)
      0, 0};                          // checksum
  uint8_t a = 0, b = 0;
  for (size_t i = 2; i < m.size() - 2; i++) {  // Fletcher checksum, as the UBX protocol asks
    a = static_cast<uint8_t>(a + m[i]);
    b = static_cast<uint8_t>(b + a);
  }
  m[22] = a;
  m[23] = b;
  return m;
}

class GpsScheduler {
 public:
  static constexpr double MOVING_KMH = 8.0;      // above walking speed and GPS noise
  static constexpr double MOVED_M = 150.0;       // above the drift of a parked receiver
  static constexpr float ENGINE_RUNNING_V = 13.3f;  // alternator voltage on the starter battery
  static constexpr uint32_t FIX_TIMEOUT_MS = 90000; // no sky view: stop trying, save power
  // Stay in moving mode through traffic lights and short stops.
  static constexpr uint32_t STOPPED_MS = 600000;

  /// Report the starter battery voltage. Mains charging can also raise it; the only
  /// effect is a few extra fixes.
  void starter_voltage(float volts, uint32_t now_ms) {
    if (volts >= ENGINE_RUNNING_V) mark_moving_(now_ms);
  }

  /// Report a valid position. Ends the current measurement.
  void on_fix(double lat, double lon, double kmh, uint32_t now_ms) {
    if (kmh >= MOVING_KMH || (has_fix_ && distance_m(lat_, lon_, lat, lon) >= MOVED_M)) mark_moving_(now_ms);
    lat_ = lat;
    lon_ = lon;
    has_fix_ = true;
    searching_ = false;
  }

  /// Returns true while the receiver must be on. Intervals in ms, from the settings.
  bool tick(uint32_t now_ms, uint32_t parked_ms, uint32_t moving_ms) {
    if (moving_ && now_ms - moving_since_ms_ >= STOPPED_MS) moving_ = false;
    if (searching_) {
      if (now_ms - started_ms_ >= FIX_TIMEOUT_MS) searching_ = false;
    } else if (!started_ || now_ms - started_ms_ >= (moving_ ? moving_ms : parked_ms)) {
      started_ = true;
      searching_ = true;
      started_ms_ = now_ms;
    }
    return searching_;
  }

  /// Look for a position now, whatever the interval says.
  void refresh() {
    if (!searching_) started_ = false;
  }

  /// Forget everything; used when the probe is switched off.
  void reset() { *this = GpsScheduler(); }
  bool moving() const { return moving_; }

 private:
  void mark_moving_(uint32_t now_ms) {
    moving_ = true;
    moving_since_ms_ = now_ms;
  }
  double lat_ = 0, lon_ = 0;
  bool has_fix_ = false, started_ = false, searching_ = false, moving_ = false;
  uint32_t started_ms_ = 0, moving_since_ms_ = 0;
};

}  // namespace camper
