// camper_roypow.h - fetches the values of a RoyPow or PowerUrus battery.
//
// Used by: packages/probes/powerurus.yaml. The messages are decoded in camper_core
// (roypow.h). Only reads: it asks for two pages of values and never changes the battery.
//
// The battery does not broadcast its values like the Victron devices, it must be
// connected to. It accepts one connection at a time, so we disconnect after every
// reading; otherwise the RoyPow fish app could never connect.
#pragma once

#include "esphome/components/ble_client/ble_client.h"
#include "esphome/components/camper_core/probe.h"
#include "esphome/components/camper_core/roypow.h"
#include "esphome/core/component.h"

namespace camper {

class CamperRoypow : public esphome::Component, public esphome::ble_client::BLEClientNode {
 public:
  /// Channels of the probe, in the order of packages/probes/powerurus.yaml.
  enum Value : uint8_t { LEVEL, CURRENT, POWER, VOLTAGE, REMAINING, TIME_LEFT, TEMPERATURE, STATE };

  explicit CamperRoypow(ValueProbe *probe) : probe_(probe) {}

  void setup() override;
  void loop() override;
  void gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                           esp_ble_gattc_cb_param_t *param) override;

 private:
  enum class Phase : uint8_t {
    IDLE,
    WAITING,     // for the end of the normal scan, which the other devices need
    CONNECTING,  // scanning for the battery and connecting
    ASKING,
  };
  static constexpr uint32_t CONNECT_TIMEOUT_MS = 25000;
  static constexpr uint32_t ANSWER_TIMEOUT_MS = 2000;
  static constexpr uint32_t SETTLE_MS = 300;  // after switching the notifications on
  static constexpr uint8_t TRIES = 3;         // per page

  void enter_(Phase phase);
  void ask_();
  void publish_();
  void finish_(const char *problem);

  ValueProbe *probe_;
  RoypowReader reader_;
  Phase phase_ = Phase::IDLE;
  uint32_t phase_ms_ = 0, asked_ms_ = 0;
  uint16_t handle_ = 0;
  bool with_response_ = false, ready_ = false, asked_ = false;
  uint8_t asked_page_ = 0, tries_ = 0;
  bool failed_before_ = false;  // log a lost battery once, not every minute
};

}  // namespace camper
