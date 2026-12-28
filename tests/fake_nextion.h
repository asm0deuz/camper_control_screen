// fake_nextion.h - a Nextion display in software, for the tests and the page pictures.
//
// Follows the published instruction set: answers every command, keeps settings, sleeps
// and wakes, and loses everything when its buffer overflows. What the real display does
// beyond that document is unknown until it is tried.
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace camper {

class FakeNextion {
 public:
  static constexpr size_t BUFFER = 1024;
  /// Bytes to the panel.
  std::deque<uint8_t> out;
  /// Every command carried out, oldest first.
  std::vector<std::string> log;
  std::map<std::string, int> vars{{"dim", 100}, {"dp", 0},   {"rtc0", 2000}, {"rtc1", 1},  {"rtc2", 1},
                                  {"rtc3", 0},  {"rtc4", 0}, {"rtc5", 0},    {"bkcmd", 2}, {"sendxy", 0}, {"thup", 0}};
  bool powered = true;
  bool sleeping = false;
  bool overflowed = false;
  size_t most_waiting = 0;

  /// Bytes from the panel.
  void write(const std::string &data) {
    if (!powered) return;
    in_ += data;
    most_waiting = std::max(most_waiting, in_.size());
    if (in_.size() > BUFFER) {
      in_.clear();
      overflowed = true;
      answer({0x24});
    }
  }
  /// Carry out up to `count` waiting commands.
  void work(int count = 1000) {
    while (powered && count > 0) {
      const size_t end = in_.find("\xFF\xFF\xFF");
      if (end == std::string::npos) return;
      const std::string command = in_.substr(0, end);
      in_.erase(0, end + 3);
      if (command.empty()) continue;
      run_(command);
      count--;
    }
  }
  void touch(int x, int y, bool pressed) {
    if (!powered) return;
    const uint8_t code = sleeping ? 0x68 : 0x67;
    if (vars["sendxy"]) {
      answer({code, static_cast<uint8_t>(x >> 8), static_cast<uint8_t>(x), static_cast<uint8_t>(y >> 8),
              static_cast<uint8_t>(y), pressed});
    }
    if (sleeping && vars["thup"]) {
      sleeping = false;
      answer({0x87});
    }
  }
  /// Switch the supply off and on again.
  void restart() {
    in_.clear();
    vars["bkcmd"] = 2;
    vars["sendxy"] = vars["thup"] = 0;
    sleeping = false;
    powered = true;
    answer({0, 0, 0});
    answer({0x88});
  }
  void answer(std::initializer_list<int> bytes) {
    for (const int b : bytes) out.push_back(static_cast<uint8_t>(b));
    for (int i = 0; i < 3; i++) out.push_back(0xFF);
  }

 private:
  void run_(const std::string &c) {
    log.push_back(c);
    const size_t equals = c.find('=');
    if (c.rfind("get ", 0) == 0) {
      const auto it = vars.find(c.substr(4));
      if (it == vars.end()) return answer({0x1A});
      const int v = it->second;
      return answer({0x71, v & 0xFF, v >> 8 & 0xFF, v >> 16 & 0xFF, v >> 24 & 0xFF});
    }
    if (sleeping && c.rfind("sleep=", 0) != 0) return;  // ignored while asleep
    if (c.rfind("sleep=", 0) == 0) {
      sleeping = c.back() == '1';
      if (sleeping) return;
    } else if (c.rfind("xstr ", 0) != 0 && equals != std::string::npos) {
      vars[c.substr(0, equals)] = std::stoi(c.substr(equals + 1));
    } else if (c.rfind("fill ", 0) != 0 && c.rfind("line ", 0) != 0 && c.rfind("xstr ", 0) != 0 && c != "page 0") {
      return answer({0x00});
    }
    if (vars["bkcmd"] == 3) answer({0x01});
  }
  std::string in_;
};

}  // namespace camper
