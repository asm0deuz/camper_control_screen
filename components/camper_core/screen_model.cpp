// screen_model.cpp - see screen_model.h.
//
// One round: overview, then descriptions (only if they changed), values, settings
// (now and then) and at last a graph if a page wants one.
#include "screen_model.h"

#include <algorithm>

namespace camper {

using namespace protocol;

namespace {
constexpr uint16_t DESCRIPTION_ROWS_PER_READ = MAX_READ / DESCRIPTION_ROW;
constexpr uint16_t GRAPH_REGS = MAX_READ / 3 * 3;  // whole points only
}  // namespace

void ScreenModel::send(Command command, uint16_t a, int32_t b) {
  Request r;
  r.address = REG_COMMAND;
  r.command.assign(COMMAND_REGS, 0);
  r.command[0] = static_cast<uint16_t>(command);
  r.command[1] = a;
  put32(r.command, 2, static_cast<uint32_t>(b));
  commands_.push_back(std::move(r));
}

void ScreenModel::request_graph(HistoryKey key, Range range) {
  wanted_graph_ = {key, range};
  graph_.reset();
  incoming_.reset();
  send(Command::SELECT_HISTORY, key, static_cast<int32_t>(range));
  if (step_ == Step::GRAPH) position_ = 0;
}

std::optional<Request> ScreenModel::next(uint32_t now_ms) {
  if (waiting_) return std::nullopt;
  if (!commands_.empty()) {
    current_ = commands_.front();
    commands_.pop_front();
    waiting_ = true;
    return current_;
  }
  if (step_ == Step::DONE) {
    // A graph that was asked for does not have to wait for the next round.
    if (wanted_graph_) {
      step_ = Step::GRAPH;
      position_ = 0;
    } else if (now_ms - round_ms_ >= POLL_MS) {
      step_ = Step::OVERVIEW;
    } else {
      return std::nullopt;
    }
  }
  if (step_ == Step::OVERVIEW) {
    round_ms_ = now_ms;
    if (!started_ || now_ms - settings_ms_ >= SETTINGS_MS) need_settings_ = true;
    started_ = true;
  }
  current_ = {};
  switch (step_) {
    case Step::OVERVIEW:
      current_.address = REG_OVERVIEW;
      current_.count = OV_COUNT;
      break;
    case Step::DESCRIPTIONS:
      current_.address = REG_DESCRIPTIONS + position_ * DESCRIPTION_ROW;
      current_.count = std::min<uint16_t>(rows_() - position_, DESCRIPTION_ROWS_PER_READ) * DESCRIPTION_ROW;
      break;
    case Step::VALUES:
      current_.address = REG_VALUES + position_ * VALUE_ROW;
      current_.count = std::min<uint16_t>(rows_() - position_, ROWS_PER_READ) * VALUE_ROW;
      break;
    case Step::SETTINGS:
      current_.address = REG_SETTINGS;
      current_.count = SETTING_COUNT * 2;
      break;
    case Step::GRAPH:
      if (!incoming_) {
        current_.address = REG_HISTORY;
        current_.count = HIST_POINTS;
      } else {
        const auto total = static_cast<uint16_t>(incoming_->points.size() * 3);
        current_.address = REG_HISTORY + HIST_POINTS + position_;
        current_.count = std::min<uint16_t>(total - position_, GRAPH_REGS);
      }
      break;
    case Step::DONE: return std::nullopt;
  }
  waiting_ = true;
  return current_;
}

// Go to the next step that has work to do.
void ScreenModel::advance_() {
  position_ = 0;
  while (true) {
    step_ = static_cast<Step>(static_cast<uint8_t>(step_) + 1);
    switch (step_) {
      case Step::DESCRIPTIONS:
        if (mismatch_) {
          step_ = Step::DONE;
          return;
        }
        if (need_descriptions_ && rows_() > 0) return;
        break;
      case Step::VALUES:
        if (rows_() > 0) return;
        break;
      case Step::SETTINGS:
        if (need_settings_) return;
        break;
      case Step::GRAPH:
        ready_ = true;
        if (wanted_graph_) return;
        break;
      default: return;
    }
  }
}

void ScreenModel::on_response(std::span<const uint16_t> regs, uint32_t now_ms) {
  if (!waiting_) return;
  waiting_ = false;
  last_answer_ms_ = now_ms;
  ever_linked_ = true;
  if (current_.is_command()) {
    // The command may have changed anything: read it all again, without delay.
    const auto command = static_cast<Command>(current_.command[0]);
    if (command != Command::SELECT_HISTORY) {
      need_settings_ = true;
      if (step_ == Step::DONE) step_ = Step::OVERVIEW;
    }
    return;
  }
  if (regs.size() != current_.count) return;  // damaged: the same step is tried again
  if (current_.address == REG_SETTINGS) settings_ms_ = now_ms;
  parse_(regs);
}

void ScreenModel::on_failure(bool rejected, uint32_t now_ms) {
  if (!waiting_) return;
  waiting_ = false;
  if (rejected) {
    last_answer_ms_ = now_ms;  // a refusal is an answer, so the link works
    ever_linked_ = true;
    if (current_.is_command()) {
      rejected_ = true;
      need_settings_ = true;  // show the real value again
    }
  }
  if (!current_.is_command()) {
    if (step_ == Step::GRAPH) wanted_graph_.reset();
    step_ = Step::DONE;  // start again with the overview in the next round
  }
}

void ScreenModel::parse_(std::span<const uint16_t> regs) {
  switch (step_) {
    case Step::OVERVIEW: {
      mismatch_ = regs[OV_MAGIC] != MAGIC || regs[OV_VERSION] != PROTOCOL_VERSION;
      if (mismatch_) break;  // nothing after the version can be trusted
      const uint16_t count = std::min(regs[OV_CHANNEL_COUNT], MAX_ROWS);
      if (regs[OV_REVISION] != revision_ || count != rows_()) {
        revision_ = regs[OV_REVISION];
        channels_.resize(count);
        need_descriptions_ = true;
      }
      flags_ = regs[OV_FLAGS];
      settings_.set_low_battery((flags_ & FLAG_LOW_BATTERY) != 0);
      alarms_ = regs[OV_ALARMS];
      epoch_ = get32(regs, OV_EPOCH);
      pump_remaining_ = regs[OV_PUMP_REMAINING];
      update_ = static_cast<UpdateState>(regs[OV_UPDATE_STATE]);
      firmware_ = get_text(regs, OV_FIRMWARE, 8);
      new_firmware_ = get_text(regs, OV_NEW_FIRMWARE, 8);
      break;
    }
    case Step::DESCRIPTIONS:
      for (size_t at = 0; at + DESCRIPTION_ROW <= regs.size() && position_ < rows_(); at += DESCRIPTION_ROW) {
        const auto row = regs.subspan(at, DESCRIPTION_ROW);
        ChannelView &c = channels_[position_++];
        c.key = static_cast<HistoryKey>(row[DESC_KEY]);
        c.quantity = static_cast<Quantity>(row[DESC_KIND] >> 8);
        c.role = static_cast<Role>(row[DESC_KIND] & 0xFF);
        c.enabled = (row[DESC_FLAGS] & DESC_ENABLED) != 0;
        c.on_home = (row[DESC_FLAGS] & DESC_ON_HOME) != 0;
        c.history = (row[DESC_FLAGS] & DESC_HISTORY) != 0;
        c.bluetooth = (row[DESC_FLAGS] & DESC_BLUETOOTH) != 0;
        c.probe_name = get_text(row, DESC_PROBE, PROBE_NAME_REGS);
        c.name = get_text(row, DESC_CHANNEL, CHANNEL_NAME_REGS);
      }
      if (position_ < rows_()) return;
      need_descriptions_ = false;
      layout_version_++;
      break;
    case Step::VALUES:
      for (size_t at = 0; at + VALUE_ROW <= regs.size() && position_ < rows_(); at += VALUE_ROW) {
        const auto row = regs.subspan(at, VALUE_ROW);
        ChannelView &c = channels_[position_++];
        c.reading.status = static_cast<Status>(row[VAL_STATUS]);
        c.reading.age_ms = row[VAL_AGE] == 0xFFFF ? UINT32_MAX : row[VAL_AGE] * 1000u;
        const bool has_value = c.reading.status == Status::OK || c.reading.status == Status::STALE;
        c.reading.value = has_value ? from_wire(static_cast<int32_t>(get32(row, VAL_VALUE)), c.quantity) : NAN;
        c.offset = from_wire(static_cast<int32_t>(get32(row, VAL_OFFSET)), Quantity::NONE);
      }
      if (position_ < rows_()) return;
      break;
    case Step::SETTINGS:
      for (size_t i = 0; i < SETTING_COUNT; i++)
        settings_.set(static_cast<SettingId>(i), static_cast<int32_t>(get32(regs, i * 2)));
      need_settings_ = false;
      break;
    case Step::GRAPH: {
      if (!incoming_) {
        // Ignore a graph that does not belong to the latest request.
        if (!wanted_graph_ || regs[HIST_KEY] != wanted_graph_->first ||
            regs[HIST_RANGE] != static_cast<uint16_t>(wanted_graph_->second) || regs[HIST_COUNT] > MAX_POINTS) {
          wanted_graph_.reset();
          break;
        }
        Graph g;
        g.key = wanted_graph_->first;
        g.range = wanted_graph_->second;
        g.end = get32(regs, HIST_END);
        g.points.resize(regs[HIST_COUNT]);
        incoming_ = std::move(g);
        position_ = 0;
        return;
      }
      for (size_t at = 0; at + 3 <= regs.size() && position_ / 3u < incoming_->points.size(); at += 3, position_ += 3) {
        incoming_->points[position_ / 3] = {static_cast<int16_t>(regs[at]), static_cast<int16_t>(regs[at + 1]),
                                            static_cast<int16_t>(regs[at + 2])};
      }
      if (position_ / 3u < incoming_->points.size()) return;
      graph_ = std::move(incoming_);
      incoming_.reset();
      wanted_graph_.reset();
      break;
    }
    case Step::DONE: return;
  }
  advance_();
}

const ChannelView *ScreenModel::find(Role role) const {
  for (const auto &c : channels_) {
    if (c.enabled && c.role == role) return &c;
  }
  return nullptr;
}

uint16_t ScreenModel::alarms(uint32_t now_ms) const {
  // Values from before the link broke would be misleading, so only report the link.
  return connected(now_ms) ? alarms_ : alarm_bit(Alarm::LINK_LOST);
}

bool ScreenModel::take_rejected() {
  const bool was = rejected_;
  rejected_ = false;
  return was;
}

}  // namespace camper
