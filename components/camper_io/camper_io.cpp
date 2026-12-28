// camper_io.cpp - see camper_io.h.
#include "camper_io.h"

#include <sys/time.h>

#include <cinttypes>
#include <ctime>

#include "esphome/components/camper_core/local_time.h"
#include "esphome/components/camper_core/mqtt_messages.h"
#include "esphome/components/mqtt/mqtt_client.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#include "esphome/core/log.h"

namespace camper {

using esphome::millis;

static const char *const TAG = "camper_io";

std::span<const Channel> keep_channels(std::initializer_list<Channel> channels) {
  auto *copy = new std::vector<Channel>(channels);  // NOLINT: lives until power off
  return *copy;
}

// ------------------------------------------------------------- flash access ---

std::optional<int32_t> EspStorage::load(uint32_t key) {
  int32_t value;
  auto object = esphome::global_preferences->make_preference<int32_t>(key, true);
  if (!object.load(&value)) return std::nullopt;
  return value;
}

void EspStorage::save(uint32_t key, int32_t value) {
  auto object = esphome::global_preferences->make_preference<int32_t>(key, true);
  object.save(&value);
  // Write now instead of at ESPHome's next interval: a user who changes a setting and
  // then cuts the power expects it to be kept.
  esphome::global_preferences->sync();
}

bool EspFlashArea::open() {
  partition_ = esp_partition_find_first(static_cast<esp_partition_type_t>(0x40), ESP_PARTITION_SUBTYPE_ANY, "history");
  return partition_ != nullptr;
}
bool EspFlashArea::read(uint32_t address, void *data, uint32_t length) {
  return esp_partition_read(partition_, address, data, length) == ESP_OK;
}
bool EspFlashArea::write(uint32_t address, const void *data, uint32_t length) {
  return esp_partition_write(partition_, address, data, length) == ESP_OK;
}
bool EspFlashArea::erase_sector(uint32_t address) {
  return esp_partition_erase_range(partition_, address, FlashLog::SECTOR_SIZE) == ESP_OK;
}

// ------------------------------------------------------------ configuration ---

void CamperIo::add_probe(ValueProbe *probe, Schedule schedule, bool enabled) {
  if (!registry_.add(probe, enabled)) {
    ESP_LOGE(TAG, "Probe '%s' refused: number already used or too many channels", probe->info().name);
    return;
  }
  scheduled_.push_back({probe, schedule});
  yields_.emplace_back();
}

void CamperIo::add_poll(ValueProbe *probe, esphome::PollingComponent *component) {
  // Keep what was already connected: a probe may read several components.
  probe->on_request = [previous = probe->on_request, component] {
    if (previous) previous();
    component->update();
  };
}

void CamperIo::connect_sensor(ValueProbe *probe, uint8_t channel, esphome::sensor::Sensor *sensor) {
  sensor->add_on_state_callback([probe, channel](float value) { probe->set_value(channel, value, millis()); });
}

void CamperIo::add_rod_tank(ValueProbe *probe, esphome::GPIOPin *common, esphome::GPIOPin *drive,
                            std::initializer_list<esphome::voltage_sampler::VoltageSampler *> rods) {
  const size_t index = tanks_.size();
  tanks_.push_back({probe, common, drive, rods});
  probe->on_request = [this, index] { read_rods_(tanks_[index]); };
}

// ------------------------------------------------------------------- set-up ---

void CamperIo::setup() {
  // Pump first: whatever happened before, it must be off.
  pump_pin_->setup();
  pump_pin_->digital_write(false);
  buzzer_pin_->setup();
  buzzer_pin_->digital_write(false);
  for (auto &tank : tanks_) {
    tank.common->setup();
    tank.drive->setup();
    tank.common->digital_write(false);
    tank.drive->digital_write(false);
  }

  panel_.state.dev_upload = upload_gate_->is_open();
  settings_.begin();
  registry_.begin();
  apply_settings_();

  if (!flash_.open() || !log_.begin([this](const HistoryRecord &r) { history_.restore(r); })) {
    ESP_LOGE(TAG, "History partition missing: graphs will not survive a restart");
  }
  history_.on_point = [this](const HistoryRecord &r) { log_.add(r); };

  panel_.on_settings_changed = [this] { apply_settings_(); };
  panel_.on_refresh = [this] {
    for (auto &s : scheduled_) s.started = false;  // everything is due now
    ble_started_ = false;
    gps_schedule_.refresh();
  };
  panel_.on_set_time = [](int64_t epoch) {
    const timeval tv{static_cast<time_t>(epoch), 0};
    settimeofday(&tv, nullptr);
  };
  panel_.on_check_update = [this] {
    update_refused_ = false;
    update_->check();
  };
  panel_.on_install_update = [this] { request_update_(); };
  panel_.on_dev_upload = [this] { upload_gate_->restart(!upload_gate_->is_open()); };
}

void CamperIo::on_shutdown() {
  pump_.command(false, millis());
  log_.flush();
}

void CamperIo::dump_config() {
  ESP_LOGCONFIG(TAG, "Camper panel %s: %u probes, history %" PRIu32 " kB, graphs use %u bytes", panel_.state.firmware.c_str(),
                (unsigned) registry_.size(), flash_.size() / 1024, (unsigned) history_.memory_bytes());
}

uint32_t CamperIo::interval_ms_(Schedule schedule) const {
  constexpr uint32_t MINUTE = 60000;
  switch (schedule) {
    case Schedule::TANK: return settings_.effective(SettingId::TANK_INTERVAL_MIN) * MINUTE;
    case Schedule::BLUETOOTH: return settings_.effective(SettingId::BLE_INTERVAL_MIN) * MINUTE;
    case Schedule::GPS: return settings_.effective(SettingId::GPS_PARKED_MIN) * MINUTE;
    default: return FAST_MS;
  }
}

// Called after any change of a setting or a probe switch.
void CamperIo::apply_settings_() {
  pump_.set_feature(settings_.get(SettingId::PUMP_FEATURE) != 0);
  pump_.set_time_limit(settings_.get(SettingId::PUMP_TIMEOUT_MIN) * 60000);
  for (auto &s : scheduled_) {
    // One missed reading is normal, for example a lost Bluetooth message. Two and a
    // half intervals without a value is not. The minute covers short intervals.
    s.probe->set_stale_ms(interval_ms_(s.schedule) / 2 * 5 + 60000);
  }
  discovery_needed_ = true;
}

// ----------------------------------------------------------------- measuring ---

void CamperIo::read_probes_(uint32_t now) {
  for (auto &s : scheduled_) {
    if (s.schedule == Schedule::GPS || s.schedule == Schedule::BLUETOOTH) continue;  // own timing below
    if (s.started && now - s.last_ms < interval_ms_(s.schedule)) continue;
    s.started = true;
    s.last_ms = now;
    s.probe->request();
    return;  // one probe per loop, so that the loop stays short
  }

  // A scan ends by itself after the duration set in packages/network.yaml.
  if (registry_.any_enabled(Transport::BLUETOOTH) &&
      (!ble_started_ || now - ble_ms_ >= interval_ms_(Schedule::BLUETOOTH))) {
    ble_started_ = true;
    ble_ms_ = now;
    ble_->start_scan_if_idle();
  }
}

// Takes about 5 ms. The current flows for that short time only and in both
// directions, so that the rods do not corrode and the water is not electrolysed.
void CamperIo::read_rods_(const RodTank &tank) {
  constexpr uint32_t SETTLE_US = 1000;  // longer than 47 kOhm needs to charge the cable
  std::array<RodSample, 3> samples{};
  tank.common->digital_write(true);
  esphome::delayMicroseconds(SETTLE_US);
  for (size_t i = 0; i < tank.rods.size(); i++) samples[i].a_high = tank.rods[i]->sample();
  tank.common->digital_write(false);
  tank.drive->digital_write(true);
  esphome::delayMicroseconds(SETTLE_US);
  for (size_t i = 0; i < tank.rods.size(); i++) samples[i].b_high = tank.rods[i]->sample();
  tank.drive->digital_write(false);

  const uint32_t now = millis();
  if (tank.rods.size() == 1) {
    tank.probe->set_value(0, rod_is_wet(samples[0]) ? 1 : 0, now);
    return;
  }
  const auto level = tank_level({rod_is_wet(samples[0]), rod_is_wet(samples[1]), rod_is_wet(samples[2])});
  tank.probe->set_value(0, level ? *level : NAN, now);
}

void CamperIo::gps_tick_(uint32_t now) {
  if (gps_ == nullptr) return;
  bool wanted = false;
  if (gps_probe_->running()) {
    const uint32_t moving = settings_.effective(SettingId::GPS_MOVING_MIN) * 60000;
    wanted = gps_schedule_.tick(now, interval_ms_(Schedule::GPS), moving);
  } else {
    gps_schedule_.reset();
  }
  if (wanted != gps_on_) {
    gps_on_ = wanted;
    if (wanted) {
      gps_->write_byte(0xFF);  // any byte wakes the receiver
    } else {
      gps_->write_array(ubx_sleep_message());
    }
    return;
  }
  if (!wanted || gps_->get_age(esphome::gps::GPS_FIELD_LOCATION) > 2000) return;

  const auto &data = gps_->get_data();
  // Fewer than 4 satellites or a high dilution gives positions that jump around.
  if (data.satellites < 4 || (data.has(esphome::gps::GPS_FIELD_HDOP) && data.hdop_e2 > 500)) return;
  const double lat = data.latitude_e7 / 1e7, lon = data.longitude_e7 / 1e7;
  const float speed = data.has(esphome::gps::GPS_FIELD_SPEED) ? data.speed_kmh() : 0;
  gps_probe_->set_value(0, lat, now);
  gps_probe_->set_value(1, lon, now);
  gps_probe_->set_value(2, speed, now);
  gps_probe_->set_value(3, data.satellites, now);
  gps_schedule_.on_fix(lat, lon, speed, now);

  // Without internet the GPS time is the next best clock.
  if (!time_valid(::time(nullptr)) && data.has(esphome::gps::GPS_FIELD_DATE)) {
    const int64_t epoch =
        days_from_civil(data.year, data.month, data.day) * 86400 + data.hour * 3600 + data.minute * 60 + data.second;
    if (time_valid(epoch)) panel_.on_set_time(epoch);
  }
}

// ------------------------------------------------------------------ main loop ---

void CamperIo::loop() {
  const uint32_t now = millis();
  uint8_t byte;
  while (display_uart_->available() > 0 && display_uart_->read_byte(&byte)) display_.receive(byte, now);
  display_.tick(now);
  read_probes_(now);
  if (now - second_ms_ >= 1000) {
    second_ms_ = now;
    every_second_(now);
  }
  if (now - minute_ms_ >= 60000) {
    minute_ms_ = now;
    every_minute_(now);
  }
  // Beeps of 150 ms with equal pauses.
  if (beeps_ > 0 && now - beep_ms_ >= 150) {
    beep_ms_ = now;
    beeps_--;
    buzzer_pin_->digital_write(beeps_ % 2 != 0);
  }
}

void CamperIo::every_second_(uint32_t now) {
  gps_tick_(now);
  pump_.tick(now);

  SystemState &state = panel_.state;
  const time_t epoch = ::time(nullptr);
  state.epoch = time_valid(epoch) ? epoch : 0;
  state.main_known = main_input_->has_state();
  state.main_on = state.main_known && main_input_->state;
  state.wifi = esphome::wifi::global_wifi_component->is_connected();
  state.mqtt = esphome::mqtt::global_mqtt_client->is_connected();

  // Low-battery saving and the engine check need fresh, trusted voltages.
  const Reading leisure = registry_.read_role(Role::LEISURE_VOLTAGE, now);
  if (leisure.status == Status::OK) {
    const bool saving = low_battery_.update(static_cast<float>(leisure.value),
                                            settings_.get(SettingId::LOW_BATTERY_MV) / 1000.0f,
                                            settings_.get(SettingId::LOW_BATTERY_SAVING) != 0, now);
    if (saving != settings_.low_battery()) {
      ESP_LOGI(TAG, "Low-battery saving %s", saving ? "on" : "off");
      settings_.set_low_battery(saving);
      apply_settings_();
    }
  }
  const Reading starter = registry_.read_role(Role::STARTER_VOLTAGE, now);
  if (starter.status == Status::OK) gps_schedule_.starter_voltage(static_cast<float>(starter.value), now);

  // The alarm must also work when low-battery saving itself is switched off.
  const bool battery_low =
      leisure.status == Status::OK ? leisure.value < settings_.get(SettingId::LOW_BATTERY_MV) / 1000.0
                                   : (state.alarms & alarm_bit(Alarm::LOW_BATTERY)) != 0;
  const uint16_t before = state.alarms;
  state.alarms = alarms_.update(registry_, settings_, battery_low, now);
  if ((state.alarms & ~before) != 0) {
    // Beep for new alarms only, and never at night.
    const int zone = settings_.get(SettingId::TIME_ZONE);
    const DateTime t = local_time(state.epoch, zone);
    const bool night = state.epoch != 0 && settings_.get(SettingId::NIGHT_MODE) &&
                       is_night(t.hour * 60 + t.minute, settings_.get(SettingId::NIGHT_START),
                                settings_.get(SettingId::NIGHT_END));
    if (!night) beep_(3);
    publish_ms_ = now - 86400000;  // tell the phone at once
  }

  // Nothing else runs while the firmware is downloaded, so give the page time to say so.
  if (installing_ && now - install_ms_ >= 2000) {
    installing_ = false;
    pump_.command(false, now);  // somebody may have started it in the meantime
    update_->perform(false);
  }

  // Report the state of the update to the pages.
  switch (update_->state) {
    case esphome::update::UPDATE_STATE_AVAILABLE:
      state.update = update_refused_ ? UpdateState::REFUSED : UpdateState::AVAILABLE;
      state.new_firmware = update_->update_info.latest_version;
      // Once per daily check: a file that fails to install must not be tried for ever.
      if (settings_.get(SettingId::AUTO_UPDATE) && !auto_tried_) {
        auto_tried_ = true;
        request_update_();
      }
      break;
    case esphome::update::UPDATE_STATE_INSTALLING: state.update = UpdateState::INSTALLING; break;
    default:
      state.update = update_->status_has_error() ? UpdateState::FAILED : UpdateState::NONE;
      state.new_firmware.clear();
  }

  if (installing_) state.update = UpdateState::INSTALLING;

  if (display_.link().connected() != display_connected_) {
    display_connected_ = display_.link().connected();
    if (display_connected_) {
      ESP_LOGI(TAG, "Display connected");
    } else if (display_.on()) {
      ESP_LOGW(TAG, "Display does not answer: check its wires and nextion/README.md");
    }
  }
  if (display_.link().errors() != display_errors_) {
    display_errors_ = display_.link().errors();
    ESP_LOGW(TAG, "Display refused %" PRIu32 " commands: are its fonts loaded?", display_errors_);
  }

  if (state.wifi && time_valid(epoch) && (!update_checked_ || now - update_check_ms_ >= UPDATE_CHECK_MS)) {
    update_checked_ = true;
    update_check_ms_ = now;
    update_refused_ = false;
    auto_tried_ = false;
    update_->check();
  }

  // Send data more often while somebody is using the panel.
  const uint32_t interval =
      display_.on() ? 60000 : settings_.effective(SettingId::PHONE_INTERVAL_MIN) * 60000;
  if (state.mqtt && !mqtt_was_connected_) discovery_needed_ = true;
  mqtt_was_connected_ = state.mqtt;
  if (state.mqtt && (discovery_needed_ || now - publish_ms_ >= interval)) publish_(now, discovery_needed_);
}

void CamperIo::every_minute_(uint32_t now) {
  const int64_t epoch = panel_.state.epoch;
  if (epoch == 0) return;  // never store points with a wrong date
  const int zone = settings_.get(SettingId::TIME_ZONE);
  const auto day = static_cast<int32_t>((epoch + utc_offset(epoch, zone)) / 86400);
  for (size_t i = 0; i < registry_.size(); i++) {
    if (!registry_.enabled(i)) continue;
    const Probe &probe = registry_.probe(i);
    for (uint8_t c = 0; c < probe.channels().size(); c++) {
      const Channel &channel = probe.channels()[c];
      if (!channel.history) continue;
      const Reading r = registry_.read(i, c, now);
      const HistoryKey key = history_key(probe.info().id, c);
      history_.sample(key, channel.quantity, r.status == Status::OK ? r.value : NAN, epoch);
      if (channel.role == Role::SOLAR_YIELD_TODAY && r.status == Status::OK)
        history_.set_daily(key, channel.quantity, day, yields_[i].update(day, r.value));
    }
  }
  if (now - hour_ms_ >= 3600000) {
    hour_ms_ = now;
    if (!log_.flush()) ESP_LOGW(TAG, "Saving the graphs failed, will try again");
  }
}

// ------------------------------------------------------------- phone, updates ---

void CamperIo::publish_(uint32_t now, bool with_discovery) {
  auto *mqtt = esphome::mqtt::global_mqtt_client;
  auto send = [mqtt](const MqttMessage &m) { return mqtt->publish(m.topic, m.payload, 1, m.retain); };
  const bool location = settings_.get(SettingId::SEND_LOCATION) != 0;
  bool ok = true;
  if (with_discovery) {
    MqttOptions options;
    options.pump = pump_.feature();
    options.send_location = location;
    // Three missed messages before the phone shows "unavailable".
    options.expire_s = settings_.effective(SettingId::PHONE_INTERVAL_MIN) * 60 * 3 + 60;
    options.firmware = panel_.state.firmware;
    for (const auto &m : discovery_messages(registry_, options)) ok &= send(m);
  }
  ok &= send(state_message(registry_, panel_.state.main_on, pump_.is_on(), panel_.state.alarms, now));
  for (const auto &m : location_messages(registry_, location, now)) ok &= send(m);
  if (ok) discovery_needed_ = false;
  publish_ms_ = now;
}

void CamperIo::request_update_() {
  // A restart would stop the pump without warning, and a battery that dies during an
  // update leaves the panel dead until somebody comes with a cable.
  if (pump_.is_on() || (panel_.state.alarms & alarm_bit(Alarm::LOW_BATTERY)) != 0) {
    ESP_LOGW(TAG, "Update refused: pump running or battery low");
    update_refused_ = true;
    return;
  }
  update_refused_ = false;
  installing_ = true;
  install_ms_ = millis();
}

}  // namespace camper
