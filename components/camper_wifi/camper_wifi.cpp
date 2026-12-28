// camper_wifi.cpp - see camper_wifi.h.
#include "camper_wifi.h"

#include <esp_wifi.h>

#include <cstring>

#include "esphome/components/camper_core/storage.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace camper {

using esphome::millis;
namespace wifi = esphome::wifi;

static const char *const TAG = "camper_wifi";

void CamperWifi::setup() {
  storage_ = esphome::global_preferences->make_preference<Saved>(KEY_WIFI, true);
  Saved saved{};
  if (storage_.load(&saved)) {
    saved.name[WIFI_NAME_MAX] = saved.password[WIFI_PASSWORD_MAX] = '\0';
    saved_ = {saved.name, saved.password};
  }
  // Replaces the network of packages/network.yaml, which does not exist.
  use_(saved_);
  wifi::global_wifi_component->add_scan_results_listener(this);
}

void CamperWifi::attach(WifiSetup *setup) {
  setup_ = setup;
  setup_->on_search = search_;
  setup_->on_connect = [](const WifiLogin &login) {
    // ESPHome only changes networks reliably while Wi-Fi is off.
    wifi::global_wifi_component->disable();
    use_(login);
    wifi::global_wifi_component->enable();
  };
  setup_->on_save = [this](const WifiLogin &login) { save_(login); };
  setup_->begin(saved_);
}

void CamperWifi::use_(const WifiLogin &login) {
  if (login.name.empty()) return wifi::global_wifi_component->clear_sta();
  wifi::WiFiAP network;
  network.set_ssid(login.name);
  network.set_password(login.password);
  wifi::global_wifi_component->set_sta(network);
}

void CamperWifi::save_(const WifiLogin &login) {
  Saved saved{};
  std::strncpy(saved.name, login.name.c_str(), WIFI_NAME_MAX);
  std::strncpy(saved.password, login.password.c_str(), WIFI_PASSWORD_MAX);
  if (!storage_.save(&saved) || !esphome::global_preferences->sync()) ESP_LOGE(TAG, "Saving the network failed");
}

bool CamperWifi::search_() {
  auto *radio = wifi::global_wifi_component;
  if (radio->is_connected()) {
    // Searches between the normal traffic, so that the connection stays.
    wifi_scan_config_t config{};
    config.coex_background_scan = true;
    return esp_wifi_scan_start(&config, false) == ESP_OK;
  }
  if (radio->has_sta()) {
    // Busy trying to connect. Starting again begins with a search.
    radio->disable();
    radio->enable();
  } else {
    radio->start_scanning();
  }
  return true;
}

void CamperWifi::on_wifi_scan_results(const wifi::wifi_scan_vector_t<wifi::WiFiScanResult> &results) {
  if (setup_ == nullptr || !setup_->searching()) return;
  std::vector<WifiNetwork> networks;
  for (const auto &r : results) networks.push_back({r.get_ssid().str(), r.get_rssi(), r.get_with_auth()});
  setup_->found(std::move(networks));
}

void CamperWifi::loop() {
  if (setup_ == nullptr || (!setup_->searching() && !setup_->trying())) return;
  char name[wifi::SSID_BUFFER_SIZE] = "";
  if (wifi::global_wifi_component->is_connected()) wifi::global_wifi_component->wifi_ssid_to(name);
  setup_->tick(millis(), name);
}

}  // namespace camper
