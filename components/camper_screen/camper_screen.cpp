// camper_screen.cpp - see camper_screen.h.
#include "camper_screen.h"

#include <sys/time.h>

#include <cstdlib>
#include <ctime>

#include "esphome/components/camper_core/local_time.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/log.h"

namespace camper {

using esphome::millis;
using esphome::modbus::ResponseStatus;

static const char *const TAG = "camper_screen";

namespace {
constexpr uint32_t CLOCK_CHECK_MS = 60000;
constexpr int64_t CLOCK_TOLERANCE_S = 2;
constexpr uint32_t CONNECT_TIMEOUT_MS = 60000;
constexpr uint32_t CHECK_TIMEOUT_MS = 45000;
constexpr uint32_t INSTALL_TIMEOUT_MS = 900000;  // slow mobile connections
}  // namespace

void CamperScreen::setup() {
  backlight_->set_level(0);  // no flash of random pixels before the first page is drawn
  power_state_ = ScreenPower(millis());
  clock_->read_time();  // the clock chip kept running during deep sleep

  UiHooks hooks;
  hooks.version = version_;
#ifdef CAMPER_DEEP_SLEEP
  hooks.can_deep_sleep = true;
#endif
  hooks.epoch = [] { return static_cast<int64_t>(::time(nullptr)); };
  hooks.update_status = [this] { return update_text_; };
  hooks.update_screen = [this] { start_update_(); };
  hooks.open_upload = [this] { upload_gate_->restart(true); };
  ui_ = new Ui(model_, hooks);  // NOLINT: lives until power off
  ui_->begin(lvgl_->get_screen_active());

  if (upload_gate_->is_open()) {
    update_text_ = "upload open";
    esphome::wifi::global_wifi_component->enable();
  }
}

void CamperScreen::dump_config() { ESP_LOGCONFIG(TAG, "Camper screen %s", version_.c_str()); }

void CamperScreen::loop() {
  const uint32_t now = millis();
  talk_(now);
  power_(now);
  run_update_(now);
  if (shown_state_ != PowerState::ACTIVE) return;
  sync_clock_(now);
  ui_->tick(now);
}

// ----------------------------------------------------------- the I/O node ---

void CamperScreen::talk_(uint32_t now) {
  // Asleep: only finish what is queued, such as the announcement that we sleep. That
  // announcement keeps the I/O node from treating the silence as a broken cable.
  if (shown_state_ != PowerState::ACTIVE && model_.idle()) return;
  const auto request = model_.next(now);
  if (!request) return;
  const bool sent = request->is_command() ? write_multiple_registers(request->address, request->command)
                                          : read_holding_registers(request->address, request->count);
  if (!sent) model_.on_failure(false, now);
}

void CamperScreen::on_read_holding_registers(uint16_t, std::span<const uint16_t> registers, ResponseStatus status) {
  if (status) {
    model_.on_failure(true, millis());
  } else {
    model_.on_response(registers, millis());
  }
}
void CamperScreen::on_write_multiple_registers(uint16_t, std::span<const uint16_t>, ResponseStatus status) {
  if (status) {
    model_.on_failure(true, millis());
  } else {
    model_.on_response({}, millis());
  }
}
bool CamperScreen::on_no_response(std::span<const uint8_t>) {
  model_.on_failure(false, millis());
  return false;  // no automatic repeat: the model decides what to ask next
}
void CamperScreen::on_not_sent(std::span<const uint8_t>) { model_.on_failure(false, millis()); }

// ------------------------------------------------------------- touch and sleep ---

void CamperScreen::touch(esphome::touchscreen::TouchPoint) {
  touched_ = true;
  power_state_.touch(millis());
}
void CamperScreen::release() {
  touched_ = false;
  released_ms_ = millis();
  power_state_.release();
}

void CamperScreen::power_(uint32_t now) {
  if (touched_) power_state_.touch(now);  // holding a button is not idle
  const Settings &settings = model_.settings();
  PowerConfig config;
  config.screen_off_ms = settings.effective(SettingId::SCREEN_OFF_S) * 1000;
  config.deep_sleep_ms = settings.effective(SettingId::DEEP_SLEEP_MIN) * 60000;
  config.sleep_on_main_off = settings.get(SettingId::SLEEP_ON_MAIN_OFF) != 0;
#ifndef CAMPER_DEEP_SLEEP
  config.can_wake = false;
#endif
  // Until the I/O node says otherwise, assume that the camper is in use.
  const bool main_on = !model_.flag(protocol::FLAG_MAIN_KNOWN) || model_.flag(protocol::FLAG_MAIN_ON);
  const bool busy = update_step_ != UpdateStep::IDLE || upload_gate_->is_open();
  const PowerState state = power_state_.tick(now, config, main_on, busy);

  if (state != shown_state_) {
    if (state == PowerState::ACTIVE) {
      lvgl_->set_paused(false, false);
      sleep_requested_ = false;
    } else if (shown_state_ == PowerState::ACTIVE) {
      model_.send(protocol::Command::SCREEN_SLEEPS);
      ui_->set_shield(true);  // the touch that wakes the screen lands on the shield
      set_brightness_(0);
      lvgl_->set_paused(true, false);
    }
    shown_state_ = state;
  }

  if (state == PowerState::ACTIVE) {
    // Remove the shield a moment after the finger has left, when LVGL is done with it.
    if (!touched_ && now - released_ms_ > 100) ui_->set_shield(false);
    const DateTime t = local_time(::time(nullptr), settings.get(SettingId::TIME_ZONE));
    const bool night = settings.get(SettingId::NIGHT_MODE) != 0 && time_valid(::time(nullptr)) &&
                       is_night(t.hour * 60 + t.minute, settings.get(SettingId::NIGHT_START),
                                settings.get(SettingId::NIGHT_END));
    set_brightness_(settings.effective(night ? SettingId::NIGHT_BRIGHTNESS : SettingId::BRIGHTNESS));
  }
#ifdef CAMPER_DEEP_SLEEP
  if (state == PowerState::DEEP_SLEEP && !touched_) {
    if (!sleep_requested_) {
      sleep_requested_ = true;
      sleep_ms_ = now;
    }
    // Normally the announcement went out long ago. Never wait for a dead link.
    if (model_.idle() || now - sleep_ms_ > 2000) deep_sleep_->begin_sleep(true);
  }
#endif
}

void CamperScreen::set_brightness_(int percent) {
  if (percent == brightness_) return;
  brightness_ = percent;
  backlight_->set_level(percent / 100.0f);
}

// ----------------------------------------------------------------------- clock ---

// The I/O node has the better clock while it has internet or GPS. After a power cut
// without either, this board's clock chip is the only one that still knows the time.
void CamperScreen::sync_clock_(uint32_t now) {
  if (!model_.ready() || (clock_checked_ && now - clock_ms_ < CLOCK_CHECK_MS)) return;
  clock_checked_ = true;
  clock_ms_ = now;
  const int64_t own = ::time(nullptr), other = model_.epoch();
  if (time_valid(other)) {
    if (std::llabs(own - other) <= CLOCK_TOLERANCE_S) return;
    const timeval tv{static_cast<time_t>(other), 0};
    settimeofday(&tv, nullptr);
    clock_->write_time();
  } else if (time_valid(own)) {
    model_.send(protocol::Command::SET_TIME, 0, static_cast<int32_t>(static_cast<uint32_t>(own)));
  }
}

// ------------------------------------------------------- update of the screen ---

void CamperScreen::start_update_() {
  if (update_step_ != UpdateStep::IDLE) return;
  update_step_ = UpdateStep::CONNECTING;
  update_ms_ = millis();
  update_text_ = "connecting";
  esphome::wifi::global_wifi_component->enable();
}

void CamperScreen::finish_update_(const char *result) {
  update_text_ = result;
  update_step_ = UpdateStep::IDLE;
  if (!upload_gate_->is_open()) esphome::wifi::global_wifi_component->disable();
}

void CamperScreen::run_update_(uint32_t now) {
  using namespace esphome::update;
  const uint32_t elapsed = now - update_ms_;
  switch (update_step_) {
    case UpdateStep::IDLE: return;
    case UpdateStep::CONNECTING:
      // The certificate can only be checked with the right date.
      if (!time_valid(::time(nullptr))) return finish_update_("set the clock first");
      if (esphome::wifi::global_wifi_component->is_connected()) {
        update_text_ = "looking";
        update_step_ = UpdateStep::CHECKING;
        update_ms_ = now;
        update_->check();
      } else if (elapsed > CONNECT_TIMEOUT_MS) {
        finish_update_("no Wi-Fi");
      }
      return;
    case UpdateStep::CHECKING:
      if (elapsed < 1000) return;  // the state may still be that of an earlier check
      if (update_->state == UPDATE_STATE_AVAILABLE) {
        // A dead battery during an update leaves a dead screen.
        if ((model_.alarms(now) & alarm_bit(Alarm::LOW_BATTERY)) != 0) return finish_update_("battery too low");
        update_text_ = "installing";
        update_step_ = UpdateStep::INSTALLING;
        update_ms_ = now;
        update_->perform(false);  // restarts the board when it succeeds
      } else if (update_->state == UPDATE_STATE_NO_UPDATE) {
        finish_update_("up to date");
      } else if (update_->status_has_error() || elapsed > CHECK_TIMEOUT_MS) {
        finish_update_("check failed");
      }
      return;
    case UpdateStep::INSTALLING:
      if ((elapsed > 1000 && update_->state != UPDATE_STATE_INSTALLING) || elapsed > INSTALL_TIMEOUT_MS)
        finish_update_("install failed");
      return;
  }
}

}  // namespace camper
