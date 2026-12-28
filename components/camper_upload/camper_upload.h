// camper_upload.h - keeps the upload port for development closed in normal use.
//
// Used by: camper_io. ESPHome opens this port at every start and has no way to close
// it. But a component that is marked as failed before its start is never started, so
// nothing listens on the network. To open the port, the board restarts once with a
// flag set, and restarts again after 10 minutes to close it.
//
// Exception: safe mode, after 10 failed starts in a row, starts the upload without
// asking this gate. That is the way to repair a broken firmware.
#pragma once

#include "esphome/components/esphome/ota/ota_esphome.h"
#include "esphome/core/application.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"

namespace camper {

class UploadGate : public esphome::Component {
 public:
  static constexpr uint32_t OPEN_MS = 600000;

  explicit UploadGate(esphome::ESPHomeOTAComponent *ota) : ota_(ota) {}

  /// Must come before the upload component, which starts after Wi-Fi.
  float get_setup_priority() const override { return esphome::setup_priority::BUS; }

  void setup() override {
    // `false`: kept in memory that survives a restart but not a power cut.
    flag_ = esphome::global_preferences->make_preference<bool>(0x43414D50, false);
    bool wanted = false;
    if (flag_.load(&wanted) && wanted) {
      const bool used = false;
      flag_.save(&used);
      esphome::global_preferences->sync();
      open_ = true;
      this->set_timeout(OPEN_MS, [] { esphome::App.safe_reboot(); });
    } else {
      ota_->mark_failed();
    }
  }

  bool is_open() const { return open_; }

  /// Restart with the port open or closed. Waits a moment so that the page can
  /// still show that the button was pressed.
  void restart(bool open) {
    flag_.save(&open);
    esphome::global_preferences->sync();
    this->set_timeout(500, [] { esphome::App.safe_reboot(); });
  }

 private:
  esphome::ESPHomeOTAComponent *ota_;
  esphome::ESPPreferenceObject flag_;
  bool open_ = false;
};

}  // namespace camper
