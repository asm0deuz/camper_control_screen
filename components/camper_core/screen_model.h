// screen_model.h - the screen's copy of everything the I/O node knows.
//
// Used by: the screen node. It decides which Modbus request to send next and turns
// the answers into data the pages can show. The pages never touch registers.
#pragma once

#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "alarms.h"
#include "history.h"
#include "protocol.h"
#include "settings.h"

namespace camper {

/// One request to the I/O node: a read, or a command if `command` is not empty.
struct Request {
  uint16_t address = 0;
  uint16_t count = 0;
  std::vector<uint16_t> command;
  bool is_command() const { return !command.empty(); }
};

/// One channel as the screen sees it.
struct ChannelView {
  HistoryKey key = 0;
  Quantity quantity = Quantity::NONE;
  Role role = Role::NONE;
  bool enabled = false;
  bool on_home = false;
  bool history = false;
  bool bluetooth = false;
  std::string probe_name;
  std::string name;
  Reading reading;
  double offset = 0;
  uint8_t probe_id() const { return key >> 3; }
};

struct Graph {
  HistoryKey key = 0;
  Range range = Range::HOUR;
  int64_t end = 0;  // time of the newest point; local time for DAILY_YIELD, else UTC
  std::vector<Point> points;
};

/// Storage that forgets: the I/O node owns the settings, the screen only mirrors them.
class NoStorage : public Storage {
 public:
  std::optional<int32_t> load(uint32_t) override { return std::nullopt; }
  void save(uint32_t, int32_t) override {}
};

class ScreenModel {
 public:
  static constexpr uint32_t POLL_MS = 1000;           // time between two rounds
  static constexpr uint32_t LINK_TIMEOUT_MS = 5000;   // then the link counts as lost
  static constexpr uint32_t SETTINGS_MS = 10000;      // reread settings this often

  /// Next request to send, or nothing if it is not time yet. Send one at a time and
  /// report the result with on_response() or on_failure() before asking again.
  std::optional<Request> next(uint32_t now_ms);
  /// The answer to the last request; registers is empty for a command.
  void on_response(std::span<const uint16_t> registers, uint32_t now_ms);
  /// No answer, or the command was refused (rejected).
  void on_failure(bool rejected, uint32_t now_ms);

  /// Queue a command. It is sent before any further read.
  void send(protocol::Command command, uint16_t a = 0, int32_t b = 0);
  /// Ask for a graph. graph() returns nothing until it has fully arrived.
  void request_graph(HistoryKey key, Range range);

  bool connected(uint32_t now_ms) const { return ever_linked_ && now_ms - last_answer_ms_ < LINK_TIMEOUT_MS; }
  /// The I/O node runs firmware this screen does not understand.
  bool version_mismatch() const { return mismatch_; }
  /// True once all descriptions, values and settings have been read.
  bool ready() const { return ready_; }
  bool idle() const { return commands_.empty() && !waiting_; }

  const std::vector<ChannelView> &channels() const { return channels_; }
  const ChannelView *find(Role role) const;
  const Settings &settings() const { return settings_; }
  const std::optional<Graph> &graph() const { return graph_; }

  uint16_t flags() const { return flags_; }
  bool flag(protocol::OverviewFlag f) const { return (flags_ & f) != 0; }
  /// Alarm mask of the I/O node plus LINK_LOST.
  uint16_t alarms(uint32_t now_ms) const;
  int64_t epoch() const { return epoch_; }
  uint16_t pump_remaining() const { return pump_remaining_; }
  protocol::UpdateState update_state() const { return update_; }
  const std::string &firmware() const { return firmware_; }
  const std::string &new_firmware() const { return new_firmware_; }
  /// True once, after the I/O node refused a command.
  bool take_rejected();

  /// Goes up when the set of channels or their on/off state changed: rebuild pages.
  uint32_t layout_version() const { return layout_version_; }

 private:
  enum class Step : uint8_t { OVERVIEW, DESCRIPTIONS, VALUES, SETTINGS, GRAPH, DONE };
  void parse_(std::span<const uint16_t> regs);
  void advance_();
  uint16_t rows_() const { return static_cast<uint16_t>(channels_.size()); }

  NoStorage storage_;
  Settings settings_{storage_};
  std::vector<ChannelView> channels_;
  std::optional<Graph> graph_, incoming_;
  std::optional<std::pair<HistoryKey, Range>> wanted_graph_;
  std::deque<Request> commands_;
  Request current_;
  bool waiting_ = false;

  Step step_ = Step::OVERVIEW;
  uint16_t position_ = 0;  // next row or point within the step
  uint32_t round_ms_ = 0, settings_ms_ = 0, last_answer_ms_ = 0;
  bool started_ = false, ever_linked_ = false, ready_ = false, mismatch_ = false, rejected_ = false;
  bool need_descriptions_ = true, need_settings_ = true;

  uint16_t revision_ = 0, flags_ = 0, alarms_ = 0, pump_remaining_ = 0;
  int64_t epoch_ = 0;
  protocol::UpdateState update_ = protocol::UpdateState::NONE;
  std::string firmware_, new_firmware_;
  uint32_t layout_version_ = 0;
};

}  // namespace camper
