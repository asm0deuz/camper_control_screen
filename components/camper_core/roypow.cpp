// roypow.cpp - see roypow.h.
#include "roypow.h"

#include <algorithm>

namespace camper {

namespace {
constexpr std::array<uint8_t, 3> HEAD = {0xEA, 0xD1, 0x01};
constexpr uint8_t TAIL = 0xF5;
// Text that the Bluetooth module inside the battery sometimes adds.
constexpr std::array<uint8_t, 9> MODULE_TEXT = {'A', 'T', '+', 'S', 'T', 'A', 'T', '\r', '\n'};

template<size_t N> bool starts_with(std::span<const uint8_t> data, const std::array<uint8_t, N> &start) {
  return data.size() >= N && std::equal(start.begin(), start.end(), data.begin());
}

uint8_t check_byte(std::span<const uint8_t> data) {
  uint8_t x = 0;
  for (const uint8_t b : data) x ^= b;
  return x;
}
}  // namespace

BatteryState RoypowValues::state() const {
  if (warning) return BatteryState::WARNING;
  if (!output_on) return BatteryState::OUTPUT_OFF;
  // Below 0.05 A it is measuring noise.
  if (current > 0.05) return BatteryState::CHARGING;
  return current < -0.05 ? BatteryState::IN_USE : BatteryState::RESTING;
}

std::vector<uint8_t> RoypowReader::question(uint8_t page) {
  std::vector<uint8_t> m(HEAD.begin(), HEAD.end());
  m.insert(m.end(), {4, 0xFF, page});
  m.push_back(check_byte(std::span(m).subspan(HEAD.size())));
  m.push_back(TAIL);
  return m;
}

void RoypowReader::receive(std::span<const uint8_t> packet) {
  if (starts_with(packet, MODULE_TEXT)) packet = packet.subspan(MODULE_TEXT.size());
  if (packet.empty()) return;
  // A new start only counts if no message is being received: its data could look alike.
  if (message_.empty() && !starts_with(packet, HEAD)) return;
  message_.insert(message_.end(), packet.begin(), packet.end());
  if (message_.size() <= HEAD.size()) {
    message_.clear();
    return;
  }
  const size_t length = HEAD.size() + 1 + message_[HEAD.size()];
  if (message_.size() < length) return;
  message_.resize(length);  // the module text may follow
  const auto checked = std::span(message_).subspan(HEAD.size(), length - HEAD.size() - 2);
  if (length >= 8 && message_[length - 1] == TAIL && message_[length - 2] == check_byte(checked)) decode_();
  message_.clear();
}

void RoypowReader::decode_() {
  const auto &m = message_;
  auto number = [&m](size_t at) { return m[at] << 8 | m[at + 1]; };
  const uint8_t page = m[5];
  RoypowValues &v = values_;
  if (page == 3) {
    if (m.size() < 27) return;
    v.current = number(7) / 100.0 * ((m[6] & 1) != 0 ? -1 : 1);
    v.warning = (m[9] | m[10] | m[11]) != 0;
    v.output_on = (m[24] & 2) != 0;
    // Sensors start at 14; 24 is the next field we know, so more than 10 cannot be right.
    v.has_temperature = m[13] > 0 && m[13] <= 10;
    if (v.has_temperature) v.temperature = *std::max_element(m.begin() + 14, m.begin() + 14 + m[13]) - 40;
  } else if (page == 4) {
    if (m.size() < 51) return;
    v.level = m[7];
    v.remaining_ah = (number(24) * 65536.0 + number(27)) / 1000;  // byte 26 is a marker
    v.has_hours_left = number(30) != 0xFFFF;
    v.hours_left = number(30) / 60.0;
    v.voltage = number(47) / 100.0;
  } else {
    return;
  }
  seen_ |= 1 << page;
}

}  // namespace camper
