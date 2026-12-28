// camper_roypow.h - fetches the values of a RoyPow or PowerUrus battery.
//
// Used by: packages/probes/powerurus.yaml. Only connects the Bluetooth hardware to
// camper_core, which decides when to connect (roypow_link.h) and understands the
// messages (roypow.h). Only reads: it never changes anything in the battery.
//
// The battery does not broadcast its values like the Victron devices, it must be
// connected to.
#pragma once

#include "esphome/components/ble_client/ble_client.h"
#include "esphome/components/camper_core/probe.h"
#include "esphome/components/camper_core/roypow_link.h"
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
  void send_(std::vector<uint8_t> message);
  void publish_(const RoypowValues &values);
  void disconnect_();

  ValueProbe *probe_;
  RoypowLink link_;
  uint16_t handle_ = 0;
  bool with_response_ = false;
};

}  // namespace camper
