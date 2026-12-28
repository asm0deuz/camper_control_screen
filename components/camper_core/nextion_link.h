// nextion_link.h - the serial conversation with a Nextion display.
//
// Used by: panel_display.h. Knows bytes and timing, but nothing about pages.
// Protocol: https://nextion.tech/instruction-set/
//
// Every command ends with three bytes 0xFF. The display is set to answer each one, and
// the answers are used to never send more than it can store: it forgets everything
// when its 1024 byte buffer overflows.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace camper {

class NextionLink {
 public:
  static constexpr size_t MAX_UNANSWERED = 700;  // bytes, below the 1024 of the display
  static constexpr size_t MAX_PER_TICK = 256;    // bytes, so that sending never blocks long
  static constexpr uint32_t TIMEOUT_MS = 1000;   // without answer the display is gone
  static constexpr uint32_t RETRY_MS = 2000;     // then try to start it again this often

  /// write: puts bytes on the serial port.
  explicit NextionLink(std::function<void(const std::string &)> write) : write_(std::move(write)) {}

  /// The display (re)started, woke up or lost what was sent: it shows an empty page.
  std::function<void()> on_ready;
  /// The display does not answer. Repeated at every failed attempt to start it.
  std::function<void()> on_lost;
  std::function<void(int x, int y, bool pressed)> on_touch;
  /// The display woke up by itself because it was touched.
  std::function<void()> on_wake;
  /// Answer to a "get" command.
  std::function<void(const std::string &command, int32_t value)> on_number;

  void send(std::string command) { queue_.push_back(std::move(command)); }
  /// Switch the display off. It stays silent until it is touched or wake() is called.
  void sleep();
  /// Switch it on again. on_ready follows as soon as it can be drawn on.
  void wake();

  void receive(uint8_t byte, uint32_t now_ms);
  /// Send what is waiting and watch for a missing answer. Call from loop().
  void tick(uint32_t now_ms);

  bool connected() const { return connected_; }
  bool sleeping() const { return sleeping_; }
  /// Everything sent so far has been carried out.
  bool idle() const { return queue_.empty() && unanswered_.empty(); }
  /// Commands the display refused. More than 0 means a fault in our code or its file.
  uint32_t errors() const { return errors_; }

 private:
  void start_(uint32_t now_ms);
  void forget_();
  void handle_(uint32_t now_ms);
  void answered_(uint8_t code);

  std::function<void(const std::string &)> write_;
  std::deque<std::string> queue_, unanswered_;
  size_t unanswered_bytes_ = 0;
  std::vector<uint8_t> in_;
  uint32_t last_answer_ms_ = 0, last_start_ms_ = 0;
  bool started_ = false, connected_ = false, sleeping_ = false, sleep_sent_ = false;
  uint32_t errors_ = 0;
};

}  // namespace camper
