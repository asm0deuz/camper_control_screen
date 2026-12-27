// io_server.h - answers the screen's Modbus requests on the I/O node.
//
// Used by: the I/O node. Contains no Modbus framing (ESPHome does that), only the
// meaning of the registers. This is also where commands are checked: the screen is
// never trusted to know the rules.
#pragma once

#include <functional>
#include <string>

#include "history.h"
#include "output_module.h"
#include "probe_registry.h"
#include "protocol.h"
#include "settings.h"

namespace camper {

/// Facts the server cannot work out itself, kept up to date by camper_io.
struct SystemState {
  int64_t epoch = 0;  // UTC, 0 = unknown
  bool main_on = false;
  bool main_known = false;
  bool wifi = false;
  bool mqtt = false;
  bool dev_upload = false;
  uint16_t alarms = 0;
  protocol::UpdateState update = protocol::UpdateState::NONE;
  std::string firmware;
  std::string new_firmware;
};

class IoServer {
 public:
  // The screen asks something every second, so 10 s without a request is a lost link.
  static constexpr uint32_t LINK_TIMEOUT_MS = 10000;

  IoServer(ProbeRegistry &registry, Settings &settings, HistoryStore &history, PumpOutput &pump)
      : registry_(registry), settings_(settings), history_(history), pump_(pump) {}

  SystemState state;

  /// Actions that need hardware. Each is optional.
  std::function<void(int64_t epoch)> on_set_time;
  std::function<void()> on_check_update;
  std::function<void()> on_install_update;
  std::function<void(bool on)> on_dev_upload;
  std::function<void()> on_refresh;
  std::function<void()> on_settings_changed;  // any setting, probe switch or offset

  /// Fill out with count registers from address. False if the address is not in use.
  bool read(uint16_t address, uint16_t count, uint16_t *out, uint32_t now_ms);

  /// Carry out a command. False if it is unknown, incomplete or not allowed.
  bool write(uint16_t address, std::span<const uint16_t> registers, uint32_t now_ms);

  /// Watch the link; call regularly. Stops the pump if the screen vanished.
  void tick(uint32_t now_ms);

  /// True if the screen asked something within the timeout.
  bool screen_active() const { return linked_; }

 private:
  uint16_t channel_count_() const;
  /// Find the probe and channel of a table row. False past the end.
  bool locate_(uint16_t row, size_t &index, uint8_t &channel) const;
  void overview_(uint16_t *out, uint32_t now_ms) const;
  void value_row_(uint16_t row, uint16_t *out, uint32_t now_ms) const;
  void description_row_(uint16_t row, uint16_t *out) const;
  void select_history_(HistoryKey key, Range range);
  bool command_(protocol::Command command, uint16_t a, int32_t b, uint32_t now_ms);

  ProbeRegistry &registry_;
  Settings &settings_;
  HistoryStore &history_;
  PumpOutput &pump_;
  std::vector<uint16_t> selected_;  // copy, so a graph cannot change while it is read
  uint32_t last_request_ms_ = 0;
  bool linked_ = false;
  bool sleep_announced_ = false;
};

}  // namespace camper
