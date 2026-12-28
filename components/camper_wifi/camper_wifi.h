// camper_wifi.h - connects to the Wi-Fi network that was chosen on the panel.
//
// Used by: camper_io. Every decision lives in camper_core (wifi_setup.h).
//
// ESPHome can save a network too, but forgets it when new firmware is installed. After
// an update from far away, the camper would stay offline. So it is saved here.
#pragma once

#include "esphome/components/camper_core/wifi_setup.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"

namespace camper {

class CamperWifi : public esphome::Component, public esphome::wifi::WiFiScanResultsListener {
 public:
  /// Before Wi-Fi starts, and before camper_io calls attach().
  float get_setup_priority() const override { return esphome::setup_priority::HARDWARE; }
  void setup() override;
  void loop() override;
  void on_wifi_scan_results(const esphome::wifi::wifi_scan_vector_t<esphome::wifi::WiFiScanResult> &results) override;

  /// Let the pages choose a network. Not called in safe mode, which has no pages.
  void attach(WifiSetup *setup);

 private:
  /// As stored in flash: never change the layout.
  struct Saved {
    char name[WIFI_NAME_MAX + 1];
    char password[WIFI_PASSWORD_MAX + 1];
  };
  static void use_(const WifiLogin &login);
  static bool search_();
  void save_(const WifiLogin &login);

  WifiSetup *setup_ = nullptr;
  esphome::ESPPreferenceObject storage_;
  WifiLogin saved_;
};

}  // namespace camper
