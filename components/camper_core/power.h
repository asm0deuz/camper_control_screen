// power.h - decides when the screen turns off, sleeps and how bright it is, and
// when low-battery saving is active.
//
// Used by: ScreenPower on the screen node, LowBatteryGuard on the I/O node.
#pragma once

#include <cstdint>

namespace camper {

enum class PowerState : uint8_t { ACTIVE, STANDBY, DEEP_SLEEP };

/// Inputs of the screen's power decisions, taken from the settings.
struct PowerConfig {
  uint32_t screen_off_ms = 60000;
  uint32_t deep_sleep_ms = 600000;  // counted from the moment the screen went off; 0 = never
  bool sleep_on_main_off = true;
  bool can_wake = true;             // false if neither touch nor a button can end deep sleep
};

class ScreenPower {
 public:
  // With the 12V main off nobody is living in the camper, so sleep almost at once.
  // Still long enough to look at the screen after waking it.
  static constexpr uint32_t MAIN_OFF_SCREEN_MS = 20000;
  static constexpr uint32_t MAIN_OFF_SLEEP_MS = 10000;

  explicit ScreenPower(uint32_t now_ms) : last_touch_ms_(now_ms) {}

  /// Report a touch. Returns true if the touch may operate buttons, false if it
  /// only woke the screen: a wake-up touch must never press what is under it.
  bool touch(uint32_t now_ms) {
    last_touch_ms_ = now_ms;
    if (state_ == PowerState::ACTIVE) return !waking_;
    state_ = PowerState::ACTIVE;
    waking_ = true;
    return false;
  }

  /// Report that the finger was lifted. Ends the wake-up touch.
  void release() { waking_ = false; }

  /// Update the state; call regularly. main_on: 12V main is on.
  /// busy: something must not be interrupted, such as a firmware update.
  PowerState tick(uint32_t now_ms, const PowerConfig &config, bool main_on, bool busy) {
    if (busy) {
      last_touch_ms_ = now_ms;  // restart the countdown when the work is done
      if (state_ == PowerState::DEEP_SLEEP) state_ = PowerState::STANDBY;
      return state_;
    }
    uint32_t off_ms = config.screen_off_ms;
    uint32_t sleep_ms = config.deep_sleep_ms;
    if (!main_on && config.sleep_on_main_off) {
      if (off_ms > MAIN_OFF_SCREEN_MS) off_ms = MAIN_OFF_SCREEN_MS;
      if (sleep_ms == 0 || sleep_ms > MAIN_OFF_SLEEP_MS) sleep_ms = MAIN_OFF_SLEEP_MS;
    }
    const uint32_t idle = now_ms - last_touch_ms_;
    if (state_ == PowerState::ACTIVE && idle >= off_ms) state_ = PowerState::STANDBY;
    if (state_ == PowerState::STANDBY && config.can_wake && sleep_ms > 0 && idle >= off_ms + sleep_ms) {
      state_ = PowerState::DEEP_SLEEP;
    }
    return state_;
  }

  PowerState state() const { return state_; }

 private:
  uint32_t last_touch_ms_;
  PowerState state_ = PowerState::ACTIVE;
  bool waking_ = false;
};

/// True if minute (after midnight, local) lies in the night. The night may pass
/// midnight. Equal start and end means no night.
inline bool is_night(int minute, int start, int end) {
  if (start == end) return false;
  return start < end ? minute >= start && minute < end : minute >= start || minute < end;
}

/// Switches low-battery saving on and off.
class LowBatteryGuard {
 public:
  // A pump or inverter pulls the voltage down for seconds; that is not a low battery.
  static constexpr uint32_t ENTER_MS = 60000;
  // The battery recovers a little as soon as loads stop. Requiring +0.3 V for
  // 10 min prevents switching back and forth.
  static constexpr float RECOVER_V = 0.3f;
  static constexpr uint32_t LEAVE_MS = 600000;

  /// Returns whether saving is active. volts must be a trusted reading; do not
  /// call when there is none, the state then stays as it was.
  bool update(float volts, float threshold, bool feature_on, uint32_t now_ms) {
    if (!feature_on) {
      active_ = false;
      pending_ = false;
      return false;
    }
    const bool wants_change = active_ ? volts >= threshold + RECOVER_V : volts < threshold;
    if (!wants_change) {
      pending_ = false;
    } else if (!pending_) {
      pending_ = true;
      since_ms_ = now_ms;
    } else if (now_ms - since_ms_ >= (active_ ? LEAVE_MS : ENTER_MS)) {
      active_ = !active_;
      pending_ = false;
    }
    return active_;
  }
  bool active() const { return active_; }

 private:
  bool active_ = false;
  bool pending_ = false;
  uint32_t since_ms_ = 0;
};

}  // namespace camper
