// camper_io.h - the always-on part of the panel: connects camper_core to hardware.
//
// Used by: the I/O node (io-node.yaml). Contains wiring and timing only. Every
// decision lives in camper_core, where it is unit tested.
#pragma once

#include <esp_partition.h>

#include <initializer_list>
#include <string>
#include <vector>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/camper_core/alarms.h"
#include "esphome/components/camper_core/flash_log.h"
#include "esphome/components/camper_core/gps_logic.h"
#include "esphome/components/camper_core/history.h"
#include "esphome/components/camper_core/io_server.h"
#include "esphome/components/camper_core/power.h"
#include "esphome/components/camper_core/sensors.h"
#include "esphome/components/camper_upload/camper_upload.h"
#include "esphome/components/esp32_ble_tracker/esp32_ble_tracker.h"
#include "esphome/components/gps/gps.h"
#include "esphome/components/http_request/update/http_request_update.h"
#include "esphome/components/modbus/modbus.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/voltage_sampler/voltage_sampler.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/preferences.h"

namespace camper {

/// When a probe is read. The intervals come from Settings > Power.
enum class Schedule : uint8_t { FAST, TANK, BLUETOOTH, GPS };

/// Copy a channel table to memory that lives as long as the program. Only called by
/// generated code at start-up, so the memory is never released on purpose.
std::span<const Channel> keep_channels(std::initializer_list<Channel> channels);

/// Settings storage in ESP32 flash (NVS).
class EspStorage : public Storage {
 public:
  std::optional<int32_t> load(uint32_t key) override;
  void save(uint32_t key, int32_t value) override;
};

/// The "history" flash partition.
class EspFlashArea : public FlashArea {
 public:
  bool open();
  uint32_t size() const override { return partition_ ? partition_->size : 0; }
  bool read(uint32_t address, void *data, uint32_t length) override;
  bool write(uint32_t address, const void *data, uint32_t length) override;
  bool erase_sector(uint32_t address) override;

 private:
  const esp_partition_t *partition_ = nullptr;
};

/// A tank measured with steel rods. See RodSample in sensors.h for the circuit.
struct RodTank {
  ValueProbe *probe;
  esphome::GPIOPin *common;  // output A, on the common rod
  esphome::GPIOPin *drive;   // output B, through 47 kOhm to every other rod
  std::vector<esphome::voltage_sampler::VoltageSampler *> rods;  // lowest rod first
};

class CamperIo : public esphome::Component, public esphome::modbus::ModbusServerDevice {
 public:
  // --- called by generated code before setup() ---
  void set_version(const char *version) { server_.state.firmware = version; }
  void add_probe(ValueProbe *probe, Schedule schedule, bool enabled);
  /// Read this component whenever the probe is due.
  void add_poll(ValueProbe *probe, esphome::PollingComponent *component);
  void connect_sensor(ValueProbe *probe, uint8_t channel, esphome::sensor::Sensor *sensor);
  void add_rod_tank(ValueProbe *probe, esphome::GPIOPin *common, esphome::GPIOPin *drive,
                    std::initializer_list<esphome::voltage_sampler::VoltageSampler *> rods);
  void set_main_input(esphome::binary_sensor::BinarySensor *input) { main_input_ = input; }
  void set_pump_pin(esphome::GPIOPin *pin) { pump_pin_ = pin; }
  void set_buzzer_pin(esphome::GPIOPin *pin) { buzzer_pin_ = pin; }
  void set_ble_tracker(esphome::esp32_ble_tracker::ESP32BLETracker *tracker) { ble_ = tracker; }
  void set_gps(esphome::gps::GPS *gps, ValueProbe *probe) {
    gps_ = gps;
    gps_probe_ = probe;
  }
  void set_update(esphome::http_request::HttpRequestUpdate *update) { update_ = update; }
  void set_upload_gate(UploadGate *gate) { upload_gate_ = gate; }

  // --- esphome::Component ---
  float get_setup_priority() const override { return esphome::setup_priority::DATA; }
  void setup() override;
  void loop() override;
  void dump_config() override;
  /// Last chance to save the graph data before a planned restart.
  void on_shutdown() override;

  // --- requests from the screen ---
  esphome::modbus::ResponseStatus on_read_registers(uint16_t address, uint16_t count,
                                                    esphome::modbus::RegisterValues &registers) override;
  esphome::modbus::ResponseStatus on_write_registers(uint16_t address,
                                                     const esphome::modbus::RegisterValues &registers) override;

 private:
  struct Scheduled {
    ValueProbe *probe;
    Schedule schedule;
    uint32_t last_ms = 0;
    bool started = false;
  };

  static constexpr uint32_t FAST_MS = 10000;
  static constexpr uint32_t UPDATE_CHECK_MS = 86400000;

  uint32_t interval_ms_(Schedule schedule) const;
  void apply_settings_();
  void read_probes_(uint32_t now);
  void read_rods_(const RodTank &tank);
  void gps_tick_(uint32_t now);
  void every_second_(uint32_t now);
  void every_minute_(uint32_t now);
  void publish_(uint32_t now, bool with_discovery);
  void install_update_();
  void beep_(uint8_t times) { beeps_ = times * 2; }

  EspStorage storage_;
  ProbeRegistry registry_{storage_};
  Settings settings_{storage_};
  HistoryStore history_;
  EspFlashArea flash_;
  FlashLog log_{flash_};
  PumpOutput pump_{[this](bool on) {
    if (pump_pin_ != nullptr) pump_pin_->digital_write(on);
  }};
  IoServer server_{registry_, settings_, history_, pump_};
  AlarmMonitor alarms_;
  LowBatteryGuard low_battery_;
  GpsScheduler gps_schedule_;
  std::vector<DailyYield> yields_;  // one per probe, only used for solar

  std::vector<Scheduled> scheduled_;
  std::vector<RodTank> tanks_;
  esphome::binary_sensor::BinarySensor *main_input_ = nullptr;
  esphome::GPIOPin *pump_pin_ = nullptr;
  esphome::GPIOPin *buzzer_pin_ = nullptr;
  esphome::esp32_ble_tracker::ESP32BLETracker *ble_ = nullptr;
  esphome::gps::GPS *gps_ = nullptr;
  ValueProbe *gps_probe_ = nullptr;
  esphome::http_request::HttpRequestUpdate *update_ = nullptr;
  UploadGate *upload_gate_ = nullptr;

  uint32_t second_ms_ = 0, minute_ms_ = 0, hour_ms_ = 0;
  uint32_t ble_ms_ = 0, publish_ms_ = 0, update_check_ms_ = 0;
  uint32_t starter_ms_ = 0;
  bool ble_started_ = false, update_checked_ = false;
  bool gps_on_ = true;  // the receiver starts together with the board
  bool mqtt_was_connected_ = false, discovery_needed_ = true;
  bool update_refused_ = false, auto_tried_ = false;
  uint8_t beeps_ = 0;  // remaining half beeps
  uint32_t beep_ms_ = 0;
};

}  // namespace camper
