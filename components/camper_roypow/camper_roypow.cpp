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
  this->probe_->on_request = [this] { this->link_.request(millis()); };
  this->probe_->on_power = [this](bool on) {
    if (!on) this->link_.stop(millis());
  };
  this->link_.on_connect = [this] {
    // ESPHome connects as soon as the scan sees the battery.
    this->parent()->set_auto_connect(true);
    global_esp32_ble_tracker->start_scan_if_idle();
  };
  this->link_.on_disconnect = [this] { this->disconnect_(); };
  this->link_.on_send = [this](const std::vector<uint8_t> &message) { this->send_(message); };
  this->link_.on_values = [this](const RoypowValues &values) { this->publish_(values); };
  this->link_.on_problem = [](const char *reason) { ESP_LOGW(TAG, "Battery: %s", reason); };
}

void CamperRoypow::loop() {
  if (!this->probe_->running()) return;
  RoypowLink::Radio radio;
  radio.scanning = global_esp32_ble_tracker->get_scanner_state() != ScannerState::IDLE;
  radio.idle = this->parent()->state() == ClientState::IDLE;
  radio.connected = this->parent()->connected();
  this->link_.tick(millis(), this->probe_->live(), radio);
}

void CamperRoypow::disconnect_() {
  this->parent()->set_auto_connect(false);
  const ClientState state = this->parent()->state();
  if (state == ClientState::CONNECTING || state == ClientState::CONNECTED || state == ClientState::ESTABLISHED)
    this->parent()->disconnect();
}

void CamperRoypow::send_(std::vector<uint8_t> message) {
  const esp_err_t err = esp_ble_gattc_write_char(
      this->parent()->get_gattc_if(), this->parent()->get_conn_id(), this->handle_, message.size(), message.data(),
      this->with_response_ ? ESP_GATT_WRITE_TYPE_RSP : ESP_GATT_WRITE_TYPE_NO_RSP, ESP_GATT_AUTH_REQ_NONE);
  if (err != ESP_OK) ESP_LOGD(TAG, "Sending failed: %d", err);
}

void CamperRoypow::publish_(const RoypowValues &v) {
  const uint32_t now = millis();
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

void CamperRoypow::gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                                       esp_ble_gattc_cb_param_t *param) {
  switch (event) {
    case ESP_GATTC_SEARCH_CMPL_EVT: {
      auto *chr = this->parent()->get_characteristic(SERVICE, CHARACTERISTIC);
      if (chr == nullptr) {
        this->link_.refuse("this is another type of battery", millis());
        return;
      }
      this->handle_ = chr->handle;
      this->with_response_ = (chr->properties & ESP_GATT_CHAR_PROP_BIT_WRITE) != 0;
      if (this->parent()->register_for_notify(this->handle_) != ESP_OK)
        this->link_.refuse("it refuses to send values", millis());
      break;
    }
    case ESP_GATTC_REG_FOR_NOTIFY_EVT:
      if (param->reg_for_notify.handle != this->handle_) break;
      this->node_state = ClientState::ESTABLISHED;
      this->link_.ready(millis());
      break;
    case ESP_GATTC_NOTIFY_EVT:
      if (param->notify.handle == this->handle_)
        this->link_.receive({param->notify.value, param->notify.value_len});
      break;
    default: break;
  }
}

}  // namespace camper
