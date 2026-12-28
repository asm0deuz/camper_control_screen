// nextion_link.cpp - see nextion_link.h.
#include "nextion_link.h"

namespace camper {

namespace {
const std::string END = "\xFF\xFF\xFF";
const std::string READY_QUESTION = "get dp";  // number of the page shown

/// Length of a message that starts with this byte, including the end mark. 0 = it
/// runs until the end mark. Numbers can contain 0xFF, so those need a fixed length.
size_t fixed_length(uint8_t first) {
  switch (first) {
    case 0x67:
    case 0x68: return 9;  // touch: x, y, pressed
    case 0x71: return 8;  // number
    default: return 0;
  }
}
}  // namespace

// Nothing that was sent or received before counts any more.
void NextionLink::forget_() {
  queue_.clear();
  unanswered_.clear();
  unanswered_bytes_ = 0;
  in_.clear();
  connected_ = false;
}

void NextionLink::start_(uint32_t now_ms) {
  forget_();
  started_ = true;
  last_start_ms_ = now_ms;
  // The first END ends a half received command. Then: wake up (it may still sleep after
  // our own restart); answer every command; report touches; wake when touched; show the
  // empty page. Until bkcmd=3 is active the display answers errors only, so these
  // answers cannot be counted. The number that follows cannot be mistaken.
  write_(END + "sleep=0" + END + "bkcmd=3" + END + "sendxy=1" + END + "thup=1" + END + "page 0" + END);
  send(READY_QUESTION);
}

void NextionLink::sleep() {
  if (sleeping_) return;
  sleeping_ = true;
  sleep_sent_ = false;
  queue_.clear();  // nobody will see what was still to be drawn
}

// The complete start is used here too: it is short, and nothing has to be known about
// what the display kept while it slept.
void NextionLink::wake() {
  sleeping_ = false;
  started_ = false;
}

void NextionLink::tick(uint32_t now_ms) {
  const bool late = !unanswered_.empty() && now_ms - last_answer_ms_ >= TIMEOUT_MS;
  if (sleeping_) {
    // Sent after the last answer has come in, because it ends the conversation.
    if (!sleep_sent_ && (unanswered_.empty() || late)) {
      forget_();
      write_("sleep=1" + END);
      sleep_sent_ = true;
    }
    return;
  }
  if (late) {
    forget_();
    if (on_lost) on_lost();
  }
  if (!started_ || (!connected_ && now_ms - last_start_ms_ >= RETRY_MS)) start_(now_ms);

  size_t sent = 0;
  while (!queue_.empty()) {
    const size_t size = queue_.front().size() + END.size();
    if (!unanswered_.empty() && unanswered_bytes_ + size > MAX_UNANSWERED) break;
    if (sent > 0 && sent + size > MAX_PER_TICK) break;
    if (unanswered_.empty()) last_answer_ms_ = now_ms;  // the clock starts now
    write_(queue_.front() + END);
    sent += size;
    unanswered_bytes_ += size;
    unanswered_.push_back(std::move(queue_.front()));
    queue_.pop_front();
  }
}

void NextionLink::receive(uint8_t byte, uint32_t now_ms) {
  in_.push_back(byte);
  const size_t fixed = fixed_length(in_[0]);
  if (fixed != 0) {
    if (in_.size() < fixed) return;
  } else if (in_.size() < 4 || in_[in_.size() - 1] != 0xFF || in_[in_.size() - 2] != 0xFF || in_[in_.size() - 3] != 0xFF) {
    if (in_.size() > 64) in_.clear();  // noise
    return;
  }
  const size_t n = in_.size();
  if (in_[n - 1] == 0xFF && in_[n - 2] == 0xFF && in_[n - 3] == 0xFF) handle_(now_ms);
  in_.clear();
}

void NextionLink::handle_(uint32_t now_ms) {
  const uint8_t code = in_[0];
  const std::vector<uint8_t> m = in_;  // the callbacks below may restart the link
  if (code == 0x67 || code == 0x68) {
    // 0x68 is a touch on a sleeping display.
    if (code == 0x68 && sleeping_) {
      wake();
      if (on_wake) on_wake();
    }
    if (on_touch) on_touch(m[1] << 8 | m[2], m[3] << 8 | m[4], m[5] == 1);
  } else if (code == 0x87) {
    if (sleeping_) {
      wake();
      if (on_wake) on_wake();
    }
  } else if (code == 0x71) {
    last_answer_ms_ = now_ms;
    if (unanswered_.empty() || unanswered_.front().rfind("get ", 0) != 0) return;
    const std::string command = unanswered_.front();
    answered_(0x01);
    const auto value = static_cast<int32_t>(m[1] | m[2] << 8 | m[3] << 16 | static_cast<uint32_t>(m[4]) << 24);
    if (!connected_) {
      connected_ = true;
      if (on_ready) on_ready();
    } else if (on_number) {
      on_number(command, value);
    }
  } else if (code == 0x24 || code == 0x88 || (code == 0x00 && m.size() == 6)) {
    // Buffer overflow, or the display has just started: begin again. Ignored while our
    // own start is still running, because the display then only reports its power-up.
    if (connected_) started_ = false;
  } else if (code <= 0x23) {
    last_answer_ms_ = now_ms;
    if (unanswered_.empty()) return;
    // A "get" is answered by its number. Whether a success code follows is not
    // documented, so it is not counted for one.
    if (code == 0x01 && unanswered_.front().rfind("get ", 0) == 0) return;
    answered_(code);
  }
}

void NextionLink::answered_(uint8_t code) {
  unanswered_bytes_ -= unanswered_.front().size() + END.size();
  unanswered_.pop_front();
  if (code != 0x01) errors_++;
}

}  // namespace camper
