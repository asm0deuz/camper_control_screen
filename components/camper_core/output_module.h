// output_module.h - optional switched outputs, today only the water pump.
//
// Used by: the I/O node, which has the final say. The 12V main is not here: only
// the physical button switches it.
#pragma once

#include <cstdint>
#include <functional>

namespace camper {

/// Interface for anything the panel can switch. Every output is an optional
/// feature: while the feature is off, the output stays off and refuses commands.
class OutputModule {
 public:
  virtual ~OutputModule() = default;
  virtual const char *name() const = 0;
  virtual void set_feature(bool enabled) = 0;
  virtual bool feature() const = 0;
  /// Ask to switch on or off. False if refused.
  virtual bool command(bool on, uint32_t now_ms) = 0;
  virtual bool is_on() const = 0;
  /// Apply time limits; call regularly.
  virtual void tick(uint32_t now_ms) = 0;
};

/// Water pump. Safety rules: off at boot, off when the feature is off, off after a
/// time limit, off when the screen disappears without having announced its sleep.
/// A forgotten or unreachable pump could otherwise empty the tank into the camper.
class PumpOutput : public OutputModule {
 public:
  /// write: sets the real output pin. Called at once with false.
  explicit PumpOutput(std::function<void(bool)> write) : write_(std::move(write)) { write_(false); }

  const char *name() const override { return "Water pump"; }

  void set_feature(bool enabled) override {
    if (!enabled) switch_(false);  // stop first, then disable
    feature_ = enabled;
  }
  bool feature() const override { return feature_; }

  bool command(bool on, uint32_t now_ms) override {
    if (!feature_) return false;
    if (on && !on_) started_ms_ = now_ms;
    switch_(on);
    return true;
  }

  bool is_on() const override { return on_; }

  /// Longest time the pump may run, in ms.
  void set_time_limit(uint32_t ms) { limit_ms_ = ms; }

  void tick(uint32_t now_ms) override {
    if (on_ && now_ms - started_ms_ >= limit_ms_) switch_(false);
  }

  /// The screen stopped answering. announced: it said before that it would sleep.
  void link_lost(bool announced) {
    if (!announced) switch_(false);
  }

  /// Seconds until the time limit stops the pump, 0 when it is off.
  uint32_t remaining_s(uint32_t now_ms) const {
    const uint32_t ran = now_ms - started_ms_;
    return on_ && ran < limit_ms_ ? (limit_ms_ - ran + 999) / 1000 : 0;
  }

 private:
  void switch_(bool on) {
    if (on == on_) return;
    on_ = on;
    write_(on);
  }
  std::function<void(bool)> write_;
  bool feature_ = false;
  bool on_ = false;
  uint32_t started_ms_ = 0;
  uint32_t limit_ms_ = 600000;
};

}  // namespace camper
