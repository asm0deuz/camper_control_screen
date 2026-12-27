// camper_screen.h - the screen node: Modbus, backlight, sleep, clock and updates.
//
// Used by: screen.yaml. The pages are in camper_ui, the rules for sleeping in
// camper_core/power.h. This file only connects them to the board.
#pragma once

#include <string>

#include "esphome/components/camper_core/power.h"
#include "esphome/components/camper_core/screen_model.h"
#include "esphome/components/camper_ui/ui.h"
#include "esphome/components/camper_upload/camper_upload.h"
#include "esphome/components/http_request/update/http_request_update.h"
#include "esphome/components/lvgl/lvgl_esphome.h"
#include "esphome/components/modbus/modbus.h"
#include "esphome/components/output/float_output.h"
#include "esphome/components/pcf85063/pcf85063.h"
#include "esphome/components/touchscreen/touchscreen.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#ifdef CAMPER_DEEP_SLEEP
#include "esphome/components/deep_sleep/deep_sleep_component.h"
#endif

namespace camper {

class CamperScreen : public esphome::Component,
                     public esphome::modbus::ModbusClientDevice,
                     public esphome::touchscreen::TouchListener {
 public:
  // --- called by generated code before setup() ---
  void set_version(const char *version) { version_ = version; }
  void set_lvgl(esphome::lvgl::LvglComponent *lvgl) { lvgl_ = lvgl; }
  void set_backlight(esphome::output::FloatOutput *backlight) { backlight_ = backlight; }
  void set_clock(esphome::pcf85063::PCF85063Component *clock) { clock_ = clock; }
  void set_update(esphome::http_request::HttpRequestUpdate *update) { update_ = update; }
  void set_upload_gate(UploadGate *gate) { upload_gate_ = gate; }
#ifdef CAMPER_DEEP_SLEEP
  void set_deep_sleep(esphome::deep_sleep::DeepSleepComponent *sleep) { deep_sleep_ = sleep; }
#endif

  // --- esphome::Component ---
  float get_setup_priority() const override { return esphome::setup_priority::LATE; }  // after LVGL
  void setup() override;
  void loop() override;
  void dump_config() override;

  // --- answers from the I/O node ---
  using esphome::modbus::ModbusClientDevice::on_no_response;
  using esphome::modbus::ModbusClientDevice::on_not_sent;
  void on_read_holding_registers(uint16_t address, std::span<const uint16_t> registers,
                                 esphome::modbus::ResponseStatus status) override;
  void on_write_multiple_registers(uint16_t address, std::span<const uint16_t> registers,
                                   esphome::modbus::ResponseStatus status) override;
  bool on_no_response(std::span<const uint8_t> request) override;
  void on_not_sent(std::span<const uint8_t> request) override;

  // --- touch panel ---
  void touch(esphome::touchscreen::TouchPoint point) override;
  void release() override;

 private:
  /// Steps of an update of the screen itself. Its Wi-Fi is only on during these.
  enum class UpdateStep : uint8_t { IDLE, CONNECTING, CHECKING, INSTALLING };

  void talk_(uint32_t now);
  void power_(uint32_t now);
  void set_brightness_(int percent);
  void sync_clock_(uint32_t now);
  void start_update_();
  void run_update_(uint32_t now);
  void finish_update_(const char *result);

  ScreenModel model_;
  Ui *ui_ = nullptr;
  ScreenPower power_state_{0};
  PowerState shown_state_ = PowerState::ACTIVE;

  std::string version_;
  esphome::lvgl::LvglComponent *lvgl_ = nullptr;
  esphome::output::FloatOutput *backlight_ = nullptr;
  esphome::pcf85063::PCF85063Component *clock_ = nullptr;
  esphome::http_request::HttpRequestUpdate *update_ = nullptr;
  UploadGate *upload_gate_ = nullptr;
#ifdef CAMPER_DEEP_SLEEP
  esphome::deep_sleep::DeepSleepComponent *deep_sleep_ = nullptr;
#endif

  int brightness_ = -1;  // last value sent to the backlight, in %
  bool touched_ = false;
  uint32_t released_ms_ = 0, clock_ms_ = 0, sleep_ms_ = 0;
  bool clock_checked_ = false, sleep_requested_ = false;

  UpdateStep update_step_ = UpdateStep::IDLE;
  uint32_t update_ms_ = 0;
  std::string update_text_;
};

}  // namespace camper
