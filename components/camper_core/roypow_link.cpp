// roypow_link.cpp - see roypow_link.h.
#include "roypow_link.h"

namespace camper {

void RoypowLink::request(uint32_t now_ms) {
  if (phase_ == Phase::IDLE) enter_(Phase::WAITING, now_ms);
}

void RoypowLink::stop(uint32_t now_ms) {
  live_tried_ = false;
  finish_(nullptr, now_ms);
}

void RoypowLink::ready(uint32_t now_ms) {
  ready_ = true;
  ready_ms_ = now_ms;
}

void RoypowLink::tick(uint32_t now_ms, bool live, const Radio &radio) {
  const uint32_t passed = now_ms - phase_ms_;
  if (!live) live_tried_ = false;
  switch (phase_) {
    case Phase::IDLE:
      // Do not wait for the next scan when somebody switches the display on.
      if (!live || (live_tried_ && passed < LIVE_RETRY_MS)) return;
      live_tried_ = true;
      enter_(Phase::WAITING, now_ms);
      return;
    case Phase::WAITING:
      if (radio.scanning || !radio.idle) {
        if (passed >= CONNECT_TIMEOUT_MS) finish_("Bluetooth stays busy", now_ms);
        return;
      }
      ready_ = false;
      enter_(Phase::CONNECTING, now_ms);
      on_connect();
      return;
    case Phase::CONNECTING:
      if (ready_) {
        if (now_ms - ready_ms_ < SETTLE_MS) return;
        reader_.reset();
        asked_page_ = 0;
        enter_(Phase::ASKING, now_ms);
      } else if (passed >= CONNECT_TIMEOUT_MS || (passed >= SEARCH_START_MS && !radio.scanning && radio.idle)) {
        finish_("not found; is the phone app connected?", now_ms);
      }
      return;
    case Phase::ASKING:
      if (reader_.complete()) {
        failed_before_ = false;
        on_values(reader_.values());
        if (live) {
          enter_(Phase::HOLDING, now_ms);
        } else {
          finish_(nullptr, now_ms);
        }
      } else if (!radio.connected) {
        finish_("connection lost", now_ms);
      } else {
        ask_(now_ms);
      }
      return;
    case Phase::HOLDING:
      if (!live) {
        finish_(nullptr, now_ms);
      } else if (!radio.connected) {
        finish_("connection lost", now_ms);
      } else if (passed >= LIVE_MS) {
        reader_.reset();
        asked_page_ = 0;
        enter_(Phase::ASKING, now_ms);
      }
      return;
  }
}

// Asks for the first page that is still missing, one at a time.
void RoypowLink::ask_(uint32_t now_ms) {
  uint8_t page = 0;
  for (const uint8_t p : RoypowReader::PAGES) {
    if (reader_.has(p)) continue;
    page = p;
    break;
  }
  if (page != asked_page_) {
    asked_page_ = page;
    tries_ = 0;
  } else if (now_ms - asked_ms_ < ANSWER_TIMEOUT_MS) {
    return;
  }
  if (++tries_ > TRIES) return finish_("no usable answer; is it a RoyPow or PowerUrus battery?", now_ms);
  asked_ms_ = now_ms;
  on_send(RoypowReader::question(page));
}

/// Disconnect until the next reading. problem: what went wrong, or nullptr.
void RoypowLink::finish_(const char *problem, uint32_t now_ms) {
  enter_(Phase::IDLE, now_ms);
  if (problem != nullptr) {
    if (!failed_before_) on_problem(problem);
    failed_before_ = true;
  }
  on_disconnect();
}

}  // namespace camper
