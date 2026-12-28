// power.h - decides when the display turns off, when it is night, and when low-battery saving is active.
//
// Used by: panel_display.h (ScreenPower) and camper_io (LowBatteryGuard).
#pragma once

#include <cstdint>

namespace camper {

/// Decides whether the display is on. While it is off, it uses almost nothing, and a
/// touch switches it on again.
class ScreenPower {
 public:
  // With the 12V main off nobody is living in the camper, so do not wait as long.
  // Still long enough to look at the screen after waking it.
  static constexpr uint32_t MAIN_OFF_SCREEN_MS = 20000;

  explicit ScreenPower(uint32_t now_ms) : last_touch_ms_(now_ms) {}

  /// Report a touch. Returns true if the touch may operate buttons, false if it
  /// only woke the screen: a wake-up touch must never press what is under it.
  bool touch(uint32_t now_ms) {
    last_touch_ms_ = now_ms;
    if (on_) return !waking_;
    on_ = true;
    waking_ = true;
    return false;
  }
  /// Report that the finger was lifted. Ends the wake-up touch.
  void release() { waking_ = false; }

  /// Returns whether the display must be on; call regularly. off_ms: time without
  /// touch. quick: do not wait longer than MAIN_OFF_SCREEN_MS. busy: something must
  /// stay visible, such as a firmware update.
  bool tick(uint32_t now_ms, uint32_t off_ms, bool quick, bool busy) {
    if (busy) {
      last_touch_ms_ = now_ms;  // restart the countdown when the work is done
    } else {
      if (quick && off_ms > MAIN_OFF_SCREEN_MS) off_ms = MAIN_OFF_SCREEN_MS;
      if (now_ms - last_touch_ms_ >= off_ms) on_ = false;
    }
    return on_;
  }
  bool on() const { return on_; }

 private:
  uint32_t last_touch_ms_;
  bool on_ = true;
  bool waking_ = false;
};

/// True if minute (after midnight, local) lies in the night. The night may pass
/// midnight. Equal start and end means no night.
inline bool is_night(int minute, int start, int end) {
  if (start == end) return false;
  return start < end ? minute >= start && minute < end : minute >= start || minute < end;
}

/// How full the leisure battery is. BETWEEN: not low, but not clearly recovered either.
enum class BatteryCheck : uint8_t { LOW, BETWEEN, GOOD, UNKNOWN };

/// Switches low-battery saving on and off.
class LowBatteryGuard {
 public:
  // A pump or inverter pulls the voltage down for seconds; that is not a low battery.
  static constexpr uint32_t ENTER_MS = 60000;
  // The battery recovers a little as soon as loads stop. Requiring a good battery for
  // 10 min prevents switching back and forth.
  static constexpr uint32_t LEAVE_MS = 600000;

  /// Returns whether saving is active. UNKNOWN leaves everything as it was.
  bool update(BatteryCheck battery, bool feature_on, uint32_t now_ms) {
    if (!feature_on) {
      active_ = false;
      pending_ = false;
      return false;
    }
    if (battery == BatteryCheck::UNKNOWN) return active_;
    const bool wants_change = battery == (active_ ? BatteryCheck::GOOD : BatteryCheck::LOW);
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
