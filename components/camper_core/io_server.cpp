// io_server.cpp - see io_server.h.
#include "io_server.h"

#include <algorithm>

#include "local_time.h"

namespace camper {

using namespace protocol;

uint16_t IoServer::channel_count_() const {
  size_t count = 0;
  for (size_t i = 0; i < registry_.size(); i++) count += registry_.probe(i).channels().size();
  return static_cast<uint16_t>(std::min<size_t>(count, MAX_ROWS));
}

bool IoServer::locate_(uint16_t row, size_t &index, uint8_t &channel) const {
  for (index = 0; index < registry_.size(); index++) {
    const auto size = registry_.probe(index).channels().size();
    if (row < size) {
      channel = static_cast<uint8_t>(row);
      return true;
    }
    row -= static_cast<uint16_t>(size);
  }
  return false;
}

void IoServer::overview_(uint16_t *out, uint32_t now_ms) const {
  const std::span<uint16_t> regs(out, OV_COUNT);
  regs[OV_MAGIC] = MAGIC;
  regs[OV_VERSION] = PROTOCOL_VERSION;
  regs[OV_REVISION] = registry_.revision();
  regs[OV_CHANNEL_COUNT] = channel_count_();
  uint16_t flags = 0;
  if (state.main_on) flags |= FLAG_MAIN_ON;
  if (state.main_known) flags |= FLAG_MAIN_KNOWN;
  if (pump_.feature()) flags |= FLAG_PUMP_FEATURE;
  if (pump_.is_on()) flags |= FLAG_PUMP_ON;
  if (settings_.low_battery()) flags |= FLAG_LOW_BATTERY;
  if (state.wifi) flags |= FLAG_WIFI;
  if (state.mqtt) flags |= FLAG_MQTT;
  if (state.dev_upload) flags |= FLAG_DEV_UPLOAD;
  regs[OV_FLAGS] = flags;
  regs[OV_ALARMS] = state.alarms;
  put32(regs, OV_EPOCH, static_cast<uint32_t>(state.epoch));
  regs[OV_PUMP_REMAINING] = static_cast<uint16_t>(std::min<uint32_t>(pump_.remaining_s(now_ms), 0xFFFF));
  regs[OV_UPDATE_STATE] = static_cast<uint16_t>(state.update);
  put_text(regs, OV_FIRMWARE, 8, state.firmware.c_str());
  put_text(regs, OV_NEW_FIRMWARE, 8, state.new_firmware.c_str());
}

void IoServer::value_row_(uint16_t row, uint16_t *out, uint32_t now_ms) const {
  size_t index;
  uint8_t channel;
  if (!locate_(row, index, channel)) return;
  const std::span<uint16_t> regs(out, VALUE_ROW);
  const Reading r = registry_.read(index, channel, now_ms);
  regs[VAL_STATUS] = static_cast<uint16_t>(r.status);
  regs[VAL_AGE] = r.age_ms == UINT32_MAX ? 0xFFFF : static_cast<uint16_t>(std::min<uint32_t>(r.age_ms / 1000, 0xFFFE));
  put32(regs, VAL_VALUE, static_cast<uint32_t>(to_wire(r.value, registry_.probe(index).channels()[channel].quantity)));
  put32(regs, VAL_OFFSET, static_cast<uint32_t>(to_wire(registry_.offset(index, channel), Quantity::NONE)));
}

void IoServer::description_row_(uint16_t row, uint16_t *out) const {
  size_t index;
  uint8_t channel;
  if (!locate_(row, index, channel)) return;
  const std::span<uint16_t> regs(out, DESCRIPTION_ROW);
  const ProbeInfo &info = registry_.probe(index).info();
  const Channel &c = registry_.probe(index).channels()[channel];
  regs[DESC_KEY] = history_key(info.id, channel);
  regs[DESC_KIND] = static_cast<uint16_t>(static_cast<uint16_t>(c.quantity) << 8 | static_cast<uint16_t>(c.role));
  uint16_t flags = 0;
  if (registry_.enabled(index)) flags |= DESC_ENABLED;
  if (c.on_home) flags |= DESC_ON_HOME;
  if (c.history) flags |= DESC_HISTORY;
  if (info.transport == Transport::BLUETOOTH) flags |= DESC_BLUETOOTH;
  regs[DESC_FLAGS] = flags;
  put_text(regs, DESC_PROBE, PROBE_NAME_REGS, info.name);
  put_text(regs, DESC_CHANNEL, CHANNEL_NAME_REGS, c.name);
}

void IoServer::select_history_(HistoryKey key, Range range) {
  // Without a valid clock there is nothing to show: return a graph full of gaps.
  int64_t now = time_valid(state.epoch) ? state.epoch : EARLIEST_VALID_TIME;
  // The slots of the production graph are local days, all others are UTC.
  if (range == Range::DAILY_YIELD) now += utc_offset(now, settings_.get(SettingId::TIME_ZONE));
  const std::vector<Point> points = history_.read(key, range, now);
  selected_.assign(HIST_POINTS + points.size() * 3, 0);
  selected_[HIST_KEY] = key;
  selected_[HIST_RANGE] = static_cast<uint16_t>(range);
  selected_[HIST_COUNT] = static_cast<uint16_t>(points.size());
  put32(selected_, HIST_END, static_cast<uint32_t>(now));
  size_t at = HIST_POINTS;
  for (const Point &p : points) {
    selected_[at++] = static_cast<uint16_t>(p.avg);
    selected_[at++] = static_cast<uint16_t>(p.min);
    selected_[at++] = static_cast<uint16_t>(p.max);
  }
}

bool IoServer::read(uint16_t address, uint16_t count, uint16_t *out, uint32_t now_ms) {
  last_request_ms_ = now_ms;
  linked_ = true;
  sleep_announced_ = false;  // it asks again, so it is awake
  if (count == 0 || count > MAX_READ) return false;
  std::fill(out, out + count, 0);

  // Copy the part of a source block [start, start + size) that was asked for.
  const uint32_t from = address, to = address + count;
  auto copy = [&](uint32_t start, const uint16_t *source, uint32_t size) {
    for (uint32_t a = std::max(from, start); a < std::min(to, start + size); a++) out[a - from] = source[a - start];
  };
  // The same for a table: only the rows that were asked for are built.
  auto table = [&](uint32_t start, uint16_t row_size, auto fill) {
    uint16_t row[DESCRIPTION_ROW];
    const uint32_t first = (from - start) / row_size;
    for (uint32_t r = first; r < MAX_ROWS && start + r * row_size < to; r++) {
      std::fill(std::begin(row), std::end(row), 0);
      fill(static_cast<uint16_t>(r), row);
      copy(start + r * row_size, row, row_size);
    }
  };

  if (to <= REG_OVERVIEW + OV_COUNT) {
    uint16_t block[OV_COUNT] = {};
    overview_(block, now_ms);
    copy(REG_OVERVIEW, block, OV_COUNT);
    return true;
  }
  if (from >= REG_VALUES && to <= REG_VALUES + MAX_ROWS * VALUE_ROW) {
    table(REG_VALUES, VALUE_ROW, [&](uint16_t r, uint16_t *row) { value_row_(r, row, now_ms); });
    return true;
  }
  if (from >= REG_DESCRIPTIONS && to <= REG_DESCRIPTIONS + MAX_ROWS * DESCRIPTION_ROW) {
    table(REG_DESCRIPTIONS, DESCRIPTION_ROW, [&](uint16_t r, uint16_t *row) { description_row_(r, row); });
    return true;
  }
  if (from >= REG_SETTINGS && to <= REG_SETTINGS + SETTING_COUNT * 2) {
    uint16_t block[SETTING_COUNT * 2];
    for (size_t i = 0; i < SETTING_COUNT; i++)
      put32(block, i * 2, static_cast<uint32_t>(settings_.get(static_cast<SettingId>(i))));
    copy(REG_SETTINGS, block, SETTING_COUNT * 2);
    return true;
  }
  if (from >= REG_HISTORY && to <= REG_HISTORY + selected_.size()) {
    copy(REG_HISTORY, selected_.data(), static_cast<uint32_t>(selected_.size()));
    return true;
  }
  return false;
}

bool IoServer::write(uint16_t address, std::span<const uint16_t> registers, uint32_t now_ms) {
  last_request_ms_ = now_ms;
  linked_ = true;
  sleep_announced_ = false;
  if (address != REG_COMMAND || registers.size() != COMMAND_REGS) return false;
  return command_(static_cast<Command>(registers[0]), registers[1], static_cast<int32_t>(get32(registers, 2)), now_ms);
}

bool IoServer::command_(Command command, uint16_t a, int32_t b, uint32_t now_ms) {
  auto run = [](auto &action, auto... args) {
    if (!action) return false;
    action(args...);
    return true;
  };
  bool ok = false;
  switch (command) {
    case Command::SET_PROBE_ENABLED:
      ok = a <= 31 && registry_.set_enabled(static_cast<uint8_t>(a), b != 0);
      break;
    case Command::SET_OFFSET:
      ok = a <= 255 && registry_.set_offset(static_cast<uint8_t>(a >> 3), a & 7, b / 1000.0);
      break;
    case Command::SET_SETTING:
      ok = a < SETTING_COUNT && settings_.set(static_cast<SettingId>(a), b);
      break;
    case Command::APPLY_PRESET:
      ok = b == 0 || b == 1;
      if (ok) settings_.apply_preset(static_cast<Preset>(b));
      break;
    case Command::RESTORE_DEFAULTS:
      ok = b >= 0 && b <= static_cast<int32_t>(SettingPage::UPDATES);
      if (ok) settings_.restore_defaults(static_cast<SettingPage>(b));
      break;
    case Command::SET_PUMP:
      return pump_.command(b != 0, now_ms);
    case Command::SCREEN_SLEEPS:
      sleep_announced_ = true;
      return true;
    case Command::SELECT_HISTORY:
      if (a > 255 || b < 0 || b >= RANGE_COUNT) return false;
      select_history_(static_cast<HistoryKey>(a), static_cast<Range>(b));
      return true;
    case Command::SET_TIME: {
      const auto epoch = static_cast<int64_t>(static_cast<uint32_t>(b));
      return time_valid(epoch) && run(on_set_time, epoch);
    }
    case Command::CHECK_UPDATE: return run(on_check_update);
    case Command::INSTALL_UPDATE: return run(on_install_update);
    case Command::DEV_UPLOAD: return run(on_dev_upload, b != 0);
    case Command::REFRESH: return run(on_refresh);
    default: return false;
  }
  if (ok && on_settings_changed) on_settings_changed();
  return ok;
}

void IoServer::tick(uint32_t now_ms) {
  if (linked_ && now_ms - last_request_ms_ > LINK_TIMEOUT_MS) {
    linked_ = false;
    pump_.link_lost(sleep_announced_);
  }
}

}  // namespace camper
