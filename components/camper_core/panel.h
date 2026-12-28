// panel.h - everything the pages may show or change, in one place.
//
// Used by: the pages (ui.h) and camper_io, which fills in `state` and the actions.
// Changes go through the functions here, so the rules are the same for every page.
#pragma once

#include <functional>
#include <string>

#include "alarms.h"
#include "history.h"
#include "local_time.h"
#include "output_module.h"
#include "probe_registry.h"
#include "settings.h"
#include "wifi_setup.h"

namespace camper {

enum class UpdateState : uint8_t { NONE, AVAILABLE, INSTALLING, FAILED, REFUSED };

/// Facts that only the hardware side knows, kept up to date by camper_io.
struct SystemState {
  int64_t epoch = 0;  // UTC, 0 = unknown
  bool main_on = false;
  bool main_known = false;
  bool wifi = false;
  bool mqtt = false;
  bool dev_upload = false;
  uint16_t alarms = 0;
  UpdateState update = UpdateState::NONE;
  std::string firmware;
  std::string new_firmware;
};

class Panel {
 public:
  Panel(ProbeRegistry &registry, Settings &settings, HistoryStore &history, PumpOutput &pump)
      : registry(registry), settings(settings), history(history), pump(pump) {}

  ProbeRegistry &registry;
  Settings &settings;
  HistoryStore &history;
  PumpOutput &pump;
  SystemState state;
  WifiSetup wifi;

  /// Actions that need hardware. Each is optional.
  std::function<void(int64_t epoch)> on_set_time;
  std::function<void()> on_check_update;
  std::function<void()> on_install_update;
  std::function<void()> on_dev_upload;
  std::function<void()> on_refresh;           // read all probes now
  std::function<void()> on_settings_changed;  // any setting, probe switch or correction

  // All of these return false, with nothing changed, if it is not allowed.
  bool set_probe(uint8_t id, bool enabled) { return changed_(registry.set_enabled(id, enabled)); }
  bool set_offset(uint8_t id, uint8_t channel, double offset) {
    return changed_(registry.set_offset(id, channel, offset));
  }
  bool set_setting(SettingId id, int32_t value) { return changed_(settings.set(id, value)); }
  void apply_preset(Preset preset) {
    settings.apply_preset(preset);
    changed_(true);
  }
  void restore_defaults(SettingPage page) {
    settings.restore_defaults(page);
    changed_(true);
  }
  bool set_time(int64_t epoch) {
    if (!time_valid(epoch) || !on_set_time) return false;
    on_set_time(epoch);
    return true;
  }

 private:
  bool changed_(bool ok) {
    if (ok && on_settings_changed) on_settings_changed();
    return ok;
  }
};

}  // namespace camper
