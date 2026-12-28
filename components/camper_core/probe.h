// probe.h - the one interface every data source implements.
//
// Used by: the whole program. Depends on: nothing but the C++ standard library.
//
// A "probe" is one physical device (a battery sense wire, a tank, the MPPT...).
// It has one or more "channels", each a single value. Screen, history, alarms,
// and MQTT only ever use this interface, so a new probe type never needs
// changes there. See docs/adding-a-probe.md.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <span>

namespace camper {

/// What a value measures. Decides its unit, decimals and storage scale.
enum class Quantity : uint8_t {
  NONE = 0,
  VOLTAGE = 1,      // V
  CURRENT = 2,      // A, positive = charging
  POWER = 3,        // W
  ENERGY = 4,       // kWh
  TEMPERATURE = 5,  // degrees Celsius
  LEVEL = 6,        // %
  CONTACT = 7,      // 0 or 1
  STATE = 8,        // device specific code
  SPEED = 9,        // km/h
  ALTITUDE = 10,    // m
  COUNT = 11,       // plain number
  LATITUDE = 12,    // degrees, north positive
  LONGITUDE = 13,   // degrees, east positive
  CHARGE = 14,      // Ah
  DURATION = 15,    // hours
};

/// What a value means in the camper. Alarms and the home page look for a role
/// instead of a probe type, so any probe can fill it.
enum class Role : uint8_t {
  NONE = 0,
  LEISURE_VOLTAGE = 1,
  STARTER_VOLTAGE = 2,
  FRESH_LEVEL = 3,
  WASTE_LEVEL = 4,
  GAS_LEVEL = 5,
  INSIDE_TEMPERATURE = 6,
  OUTSIDE_TEMPERATURE = 7,
  SOLAR_POWER = 8,
  SOLAR_YIELD_TODAY = 9,
  POSITION_LATITUDE = 10,
  POSITION_LONGITUDE = 11,
  GPS_SPEED = 12,
  BATTERY_LEVEL = 13,  // of the leisure battery, measured by the battery itself
};

/// Whether a value can be trusted. A problem is always a status and never a
/// made-up number.
enum class Status : uint8_t {
  OK = 0,
  NO_DATA = 1,   // nothing received since start
  STALE = 2,     // last value is older than the probe's timeout
  FAULT = 3,     // broken wire, impossible value
  DISABLED = 4,  // switched off in Settings > Probes
};

/// How a probe is connected. Bluetooth scanning stops when no enabled probe needs it.
enum class Transport : uint8_t { WIRED = 0, BLUETOOTH = 1 };

/// Fixed description of one value of a probe.
struct Channel {
  const char *name;        // short label, at most 15 characters
  Quantity quantity;
  Role role = Role::NONE;
  float min = -1e9f;       // a value outside min..max is reported as FAULT
  float max = 1e9f;
  bool on_home = false;    // show as a tile on the home page
  bool history = true;     // record for the graphs
};

/// Fixed description of a probe.
struct ProbeInfo {
  uint8_t id;              // 1..31, never reuse: settings and history are stored under it
  const char *name;        // at most 19 characters
  Transport transport = Transport::WIRED;
  uint32_t stale_ms = 180000;  // age in ms after which a value is no longer trusted
};

/// One measured value. `value` is only meaningful when status is OK or STALE.
/// It is a double because float loses metres of accuracy on GPS coordinates.
struct Reading {
  double value = NAN;
  Status status = Status::NO_DATA;
  uint32_t age_ms = UINT32_MAX;  // UINT32_MAX = never received
};

/// The interface of every probe. No function may block.
class Probe {
 public:
  virtual ~Probe() = default;
  virtual const ProbeInfo &info() const = 0;
  virtual std::span<const Channel> channels() const = 0;
  /// Called when the probe is enabled, also once at boot if it is enabled.
  virtual void start() = 0;
  /// Called when the probe is disabled: remove power, forget old values.
  virtual void stop() = 0;
  /// Begin a new measurement. The result appears later in read().
  virtual void request() = 0;
  /// Latest value of a channel. now_ms: current time of the millisecond counter.
  virtual Reading read(uint8_t channel, uint32_t now_ms) const = 0;
  /// Change the timeout after which values are STALE, in ms. Called when the
  /// user changes how often probes are read.
  virtual void set_stale_ms(uint32_t stale_ms) = 0;
};

/// Highest number of channels per probe. History keys rely on it.
inline constexpr uint8_t MAX_CHANNELS = 8;

/// Ready-made probe that is fed with values from outside, for example by any
/// ESPHome sensor. It handles age, range check and faults, so most probe types
/// need no C++ of their own.
class ValueProbe : public Probe {
 public:
  /// info and channels must stay valid for the life of the probe.
  ValueProbe(ProbeInfo info, std::span<const Channel> channels) : info_(info), channels_(channels) {}

  const ProbeInfo &info() const override { return info_; }
  std::span<const Channel> channels() const override { return channels_; }

  void start() override {
    running_ = true;
    if (on_power) on_power(true);
  }

  void stop() override {
    running_ = false;
    for (auto &slot : slots_) slot = {};
    if (on_power) on_power(false);
  }

  void request() override {
    if (running_ && on_request) on_request();
  }

  Reading read(uint8_t channel, uint32_t now_ms) const override {
    if (channel >= channels_.size() || channel >= MAX_CHANNELS || !slots_[channel].received) return {};
    const Slot &slot = slots_[channel];
    // Unsigned subtraction stays correct when the millisecond counter wraps after 49 days.
    const uint32_t age = now_ms - slot.at_ms;
    if (slot.fault) return {NAN, Status::FAULT, age};
    return {slot.value, age > info_.stale_ms ? Status::STALE : Status::OK, age};
  }

  void set_stale_ms(uint32_t stale_ms) override { info_.stale_ms = stale_ms; }

  /// Store a new value. NaN or a value outside the channel's range becomes a FAULT.
  /// Ignored while the probe is disabled.
  void set_value(uint8_t channel, double value, uint32_t now_ms) {
    if (!running_ || channel >= channels_.size() || channel >= MAX_CHANNELS) return;
    const Channel &c = channels_[channel];
    const bool bad = std::isnan(value) || value < c.min || value > c.max;
    slots_[channel] = {bad ? NAN : value, now_ms, true, bad};
  }

  /// Report a channel as broken, for example an open wire.
  void set_fault(uint8_t channel, uint32_t now_ms) { set_value(channel, NAN, now_ms); }

  /// Forget a channel that has no value at the moment, without calling it a fault.
  void clear_value(uint8_t channel) {
    if (channel < MAX_CHANNELS) slots_[channel] = {};
  }

  bool running() const { return running_; }

  /// Whether somebody is looking at the display. A probe that can read faster then may.
  void set_live(bool live) { live_ = live; }
  bool live() const { return live_; }

  std::function<void(bool on)> on_power;  // optional: switch the sensor's supply
  std::function<void()> on_request;       // optional: start a measurement

 private:
  struct Slot {
    double value = NAN;
    uint32_t at_ms = 0;
    bool received = false;
    bool fault = false;
  };
  ProbeInfo info_;
  std::span<const Channel> channels_;
  std::array<Slot, MAX_CHANNELS> slots_{};
  bool running_ = false;
  bool live_ = false;
};

/// Unit text for a quantity, for example "V". Empty when it has none.
inline const char *unit_of(Quantity q) {
  switch (q) {
    case Quantity::VOLTAGE: return "V";
    case Quantity::CURRENT: return "A";
    case Quantity::POWER: return "W";
    case Quantity::ENERGY: return "kWh";
    case Quantity::TEMPERATURE: return "°C";
    case Quantity::LEVEL: return "%";
    case Quantity::SPEED: return "km/h";
    case Quantity::ALTITUDE: return "m";
    case Quantity::CHARGE: return "Ah";
    case Quantity::DURATION: return "h";
    case Quantity::LATITUDE:
    case Quantity::LONGITUDE: return "°";
    default: return "";
  }
}

/// Number of decimals to display for a quantity.
inline int decimals_of(Quantity q) {
  switch (q) {
    case Quantity::VOLTAGE:
    case Quantity::ENERGY: return 2;
    case Quantity::CURRENT:
    case Quantity::TEMPERATURE:
    case Quantity::CHARGE:
    case Quantity::DURATION: return 1;
    case Quantity::LATITUDE:
    case Quantity::LONGITUDE: return 5;  // 5 decimals is about 1 m
    default: return 0;
  }
}

/// True if a calibration offset makes sense for this quantity.
inline bool can_calibrate(Quantity q) {
  return q == Quantity::VOLTAGE || q == Quantity::CURRENT || q == Quantity::TEMPERATURE;
}

}  // namespace camper
