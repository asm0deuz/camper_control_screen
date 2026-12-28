// roypow_link.h - decides when to connect to a RoyPow or PowerUrus battery and what to ask.
//
// Used by: camper_roypow, which carries out the actions with the Bluetooth hardware.
//
// Normally: one short connection per reading, so that the phone app can connect in
// between. While somebody looks at the display ("live"), the connection stays open and
// the values are read again every few seconds.
#pragma once

#include <functional>
#include <span>
#include <vector>

#include "roypow.h"

namespace camper {

class RoypowLink {
 public:
  static constexpr uint32_t LIVE_MS = 2500;             // pause between two live readings
  static constexpr uint32_t LIVE_RETRY_MS = 30000;      // after a failure while live
  static constexpr uint32_t CONNECT_TIMEOUT_MS = 25000;
  static constexpr uint32_t SEARCH_START_MS = 1000;     // a scan needs a moment to begin
  static constexpr uint32_t SETTLE_MS = 300;            // after notifications are on
  static constexpr uint32_t ANSWER_TIMEOUT_MS = 2000;
  static constexpr uint8_t TRIES = 3;                   // per page

  /// What the Bluetooth hardware is doing.
  struct Radio {
    bool scanning = false;
    bool idle = true;        // no connection to the battery, nor one being made or ended
    bool connected = false;
  };

  /// Actions. All must be set.
  std::function<void()> on_connect;  // scan for the battery and connect to it
  std::function<void()> on_disconnect;
  std::function<void(const std::vector<uint8_t> &message)> on_send;
  std::function<void(const RoypowValues &values)> on_values;
  /// Reported once when reading starts to fail, not at every attempt.
  std::function<void(const char *reason)> on_problem;

  /// Ask for one reading. Ignored while one is going on.
  void request(uint32_t now_ms);
  /// End everything, because the probe was switched off.
  void stop(uint32_t now_ms);
  /// The battery is connected and sends its answers to us from now on.
  void ready(uint32_t now_ms);
  /// The connected device cannot be read.
  void refuse(const char *reason, uint32_t now_ms) { finish_(reason, now_ms); }
  void receive(std::span<const uint8_t> packet) {
    if (phase_ == Phase::ASKING) reader_.receive(packet);
  }
  /// Call from loop(). live: somebody is looking at the values.
  void tick(uint32_t now_ms, bool live, const Radio &radio);

 private:
  enum class Phase : uint8_t {
    IDLE,
    WAITING,     // for the end of the normal scan, which the other devices need
    CONNECTING,
    ASKING,
    HOLDING,     // live: connected, until the next reading
  };
  void enter_(Phase phase, uint32_t now_ms) {
    phase_ = phase;
    phase_ms_ = now_ms;
  }
  void ask_(uint32_t now_ms);
  void finish_(const char *problem, uint32_t now_ms);

  RoypowReader reader_;
  Phase phase_ = Phase::IDLE;
  uint32_t phase_ms_ = 0, asked_ms_ = 0, ready_ms_ = 0;
  uint8_t asked_page_ = 0, tries_ = 0;
  bool ready_ = false, live_tried_ = false, failed_before_ = false;
};

}  // namespace camper
