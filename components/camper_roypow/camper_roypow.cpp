// camper_roypow.cpp - see camper_roypow.h.
#include "camper_roypow.h"

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace camper {

using esphome::millis;
using esphome::esp32_ble_tracker::ClientState;
using esphome::esp32_ble_tracker::global_esp32_ble_tracker;
using esphome::esp32_ble_tracker::ScannerState;

static const char *const TAG = "camper_roypow";
static constexpr uint16_t SERVICE = 0xFFE0, CHARACTERISTIC = 0xFFE1;

void CamperRoypow::setup() {
  // camper_io asks for a reading at the interval of Settings > Power.
  this->probe_->on_request = [this] {
    if (this->phase_ == Phase::IDLE) this->enter_(Phase::WAITING);
  };
  this->probe_->on_power = [this](bool on) {
    if (!on) this->finish_(nullptr);
  };
}

void CamperRoypow::enter_(Phase phase) {
  this->phase_ = phase;
  this->phase_ms_ = millis();
}

void CamperRoypow::loop() {
  const uint32_t now = millis();
  const bool scan_idle = global_esp32_ble_tracker->get_scanner_state() == ScannerState::IDLE;
  switch (this->phase_) {
    case Phase::IDLE: return;
    case Phase::WAITING:
      if (!scan_idle || this->parent()->state() != ClientState::IDLE) {
        if (now - this->phase_ms_ > CONNECT_TIMEOUT_MS) this->finish_("Bluetooth stays busy");
        return;
      }
      this->reader_.reset();
      this->ready_ = false;
      this->enter_(Phase::CONNECTING);
      // ESPHome connects as soon as the scan sees the battery.
      this->parent()->set_auto_connect(true);
      global_esp32_ble_tracker->start_scan_if_idle();
      return;
    case Phase::CONNECTING:
      if (this->ready_) {
        if (now - this->asked_ms_ < SETTLE_MS) return;
        this->asked_ = false;
        this->tries_ = 0;
        this->enter_(Phase::ASKING);
      } else if (now - this->phase_ms_ > CONNECT_TIMEOUT_MS) {
        this->finish_("not found or not answering; is the phone app connected?");
      } else if (scan_idle && now - this->phase_ms_ > 1000 && this->parent()->state() == ClientState::IDLE) {
        this->finish_("not found; is the phone app connected?");
      }
      return;
    case Phase::ASKING:
      if (this->reader_.complete()) {
        this->publish_();
        this->finish_(nullptr);
      } else if (!this->parent()->connected()) {
        this->finish_("connection lost");
      } else {
        this->ask_();
      }
      return;
  }
}

// Asks for the first page that is still missing, one at a time.
void CamperRoypow::ask_() {
  const uint32_t now = millis();
  uint8_t page = 0;
  for (const uint8_t p : RoypowReader::PAGES) {
    if (!this->reader_.has(p)) {
      page = p;
      break;
    }
  }
  if (this->asked_ && page == this->asked_page_ && now - this->asked_ms_ < ANSWER_TIMEOUT_MS) return;
  if (!this->asked_ || page != this->asked_page_) this->tries_ = 0;
  if (++this->tries_ > TRIES) return this->finish_("no usable answer; is it a RoyPow or PowerUrus battery?");
  this->asked_page_ = page;
  this->asked_ = true;
  this->asked_ms_ = now;
  auto question = RoypowReader::question(page);
  const esp_err_t err = esp_ble_gattc_write_char(
      this->parent()->get_gattc_if(), this->parent()->get_conn_id(), this->handle_, question.size(), question.data(),
      this->with_response_ ? ESP_GATT_WRITE_TYPE_RSP : ESP_GATT_WRITE_TYPE_NO_RSP, ESP_GATT_AUTH_REQ_NONE);
  if (err != ESP_OK) ESP_LOGD(TAG, "Sending failed: %d", err);
}

void CamperRoypow::publish_() {
  const uint32_t now = millis();
  const RoypowValues &v = this->reader_.values();
  this->probe_->set_value(LEVEL, v.level, now);
  this->probe_->set_value(CURRENT, v.current, now);
  this->probe_->set_value(POWER, v.power(), now);
  this->probe_->set_value(VOLTAGE, v.voltage, now);
  this->probe_->set_value(REMAINING, v.remaining_ah, now);
  this->probe_->set_value(STATE, static_cast<int>(v.state()), now);
  if (v.has_temperature) this->probe_->set_value(TEMPERATURE, v.temperature, now);
  // The battery gives no time while it is charged: show nothing instead of an old one.
  if (v.has_hours_left) {
    this->probe_->set_value(TIME_LEFT, v.hours_left, now);
  } else {
    this->probe_->clear_value(TIME_LEFT);
  }
}

/// Disconnect until the next reading. problem: what went wrong, or nullptr.
void CamperRoypow::finish_(const char *problem) {
  if (problem != nullptr && !this->failed_before_) ESP_LOGW(TAG, "Battery: %s", problem);
  if (this->phase_ == Phase::ASKING || problem != nullptr) this->failed_before_ = problem != nullptr;
  this->phase_ = Phase::IDLE;
  this->parent()->set_auto_connect(false);
  const ClientState state = this->parent()->state();
  if (state == ClientState::CONNECTING || state == ClientState::CONNECTED || state == ClientState::ESTABLISHED)
    this->parent()->disconnect();
}

void CamperRoypow::gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                                       esp_ble_gattc_cb_param_t *param) {
  switch (event) {
    case ESP_GATTC_SEARCH_CMPL_EVT: {
      auto *chr = this->parent()->get_characteristic(SERVICE, CHARACTERISTIC);
      if (chr == nullptr) {
        this->finish_("this is another type of battery");
        return;
      }
      this->handle_ = chr->handle;
      this->with_response_ = (chr->properties & ESP_GATT_CHAR_PROP_BIT_WRITE) != 0;
      if (this->parent()->register_for_notify(this->handle_) != ESP_OK) this->finish_("it refuses to send values");
      break;
    }
    case ESP_GATTC_REG_FOR_NOTIFY_EVT:
      if (param->reg_for_notify.handle != this->handle_) break;
      this->node_state = ClientState::ESTABLISHED;
      this->ready_ = true;
      this->asked_ms_ = millis();
      break;
    case ESP_GATTC_NOTIFY_EVT:
      if (param->notify.handle == this->handle_ && this->phase_ == Phase::ASKING)
        this->reader_.receive({param->notify.value, param->notify.value_len});
      break;
    default: break;
  }
}

}  // namespace camper
