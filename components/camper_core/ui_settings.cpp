// ui_settings.cpp - the settings pages. See ui.h.
//
// The rows come from the settings table and from the list of probes, so a new setting
// or probe appears here without changes.
#include "display_text.h"
#include "ui.h"

namespace camper {

void Ui::change_setting_(SettingId id, int32_t value) {
  if (!panel_.set_setting(id, value)) toast_("Not possible right now");
}

Ui::Row Ui::setting_row_(SettingId id) {
  const SettingInfo &info = setting_info(id);
  const int32_t value = panel_.settings.get(id);
  Row row{Row::Kind::SWITCH, info.label, {}, {}, {}, {}};
  if (info.format != SettingFormat::ON_OFF) {
    row.kind = Row::Kind::STEPPER;
    row.value = setting_text(id, value);
    row.on = info.format == SettingFormat::TIME_ZONE;
    // Reads the value again: it changes while + is held.
    row.step = [this, id](int direction) {
      change_setting_(id, setting_step(id, panel_.settings.get(id), direction));
    };
    return row;
  }
  row.on = value != 0;
  row.action = [this, id, on = value == 0] {
    auto apply = [this, id, on] { change_setting_(id, on); };
    if (on && id == SettingId::PUMP_FEATURE) {
      confirm_("Is a water pump with its switch module really fitted?", "Yes, fitted", apply);
    } else if (on && id == SettingId::SEND_LOCATION) {
      confirm_("Send the position of the camper to your phone?\n\nThe company that runs the message server can see it.",
               "Send", apply);
    } else {
      apply();
    }
  };
  return row;
}

std::vector<Ui::Row> Ui::setting_rows_(SettingPage page) {
  std::vector<Row> rows;
  for (size_t i = 0; i < SETTING_COUNT; i++) {
    const auto id = static_cast<SettingId>(i);
    if (setting_info(id).page == page) rows.push_back(setting_row_(id));
  }
  return rows;
}

void Ui::build_settings_() {
  struct Entry {
    const char *text;
    Page page;
  };
  static constexpr Entry ENTRIES[] = {{"Probes", Page::PROBES},
                                      {"Wi-Fi", Page::WIFI},
                                      {"Power", Page::POWER},
                                      {"Features and warnings", Page::FEATURES},
                                      {"Date and time", Page::CLOCK},
                                      {"Updates", Page::UPDATES}};
  std::vector<Row> rows;
  for (const Entry &e : ENTRIES)
    rows.push_back({Row::Kind::LINK, e.text, {}, {}, [this, page = e.page] { show(page); }, {}});
  list_("Settings", rows);
}

// -------------------------------------------------------------------- probes ---

void Ui::build_probes_() {
  std::vector<Row> rows;
  for (size_t i = 0; i < panel_.registry.size(); i++) {
    const Probe &probe = panel_.registry.probe(i);
    const Quantity q = probe.channels()[0].quantity;  // the first channel stands for the probe
    const Reading r = panel_.registry.read(i, 0, now_ms_);
    rows.push_back({Row::Kind::LINK, probe.info().name, panel_.registry.enabled(i) ? "On" : "Off",
                    r.status == Status::OK ? value_text(r, q) + ", " + status_text(r) : status_text(r),
                    [this, id = probe.info().id] { show_probe(id); }, {}});
  }
  list_("Probes", rows, [this] { show(Page::SETTINGS); });
}

void Ui::build_probe_() {
  const int index = panel_.registry.find(probe_id_);
  if (index < 0) return message_("This probe does not exist.");
  const Probe &probe = panel_.registry.probe(index);
  const bool enabled = panel_.registry.enabled(index);
  // True if this is the only probe in use that can tell that the battery is low.
  bool only_battery = false;
  bool another = false;
  for (const auto &c : channels_()) {
    if (c.channel->role != Role::LEISURE_VOLTAGE && c.channel->role != Role::BATTERY_LEVEL) continue;
    (static_cast<int>(c.index) == index ? only_battery : another) = true;
  }
  only_battery &= !another;

  Row in_use{Row::Kind::SWITCH, "In use", {}, {},
             [this, enabled, only_battery] {
               auto apply = [this, enabled] { panel_.set_probe(probe_id_, !enabled); };
               if (enabled && only_battery) {
                 confirm_("Without this probe there is no warning for a low battery.", "Switch off", apply);
               } else {
                 apply();
               }
             },
             {}, enabled};
  std::vector<Row> rows{in_use};
  for (uint8_t i = 0; enabled && i < probe.channels().size(); i++) {
    const Channel &c = probe.channels()[i];
    const Reading r = panel_.registry.read(index, i, now_ms_);
    Row value{Row::Kind::INFO, c.name, r.status == Status::OK ? value_text(r, c.quantity) : status_text(r), {}, {}, {}};
    if (c.history) value.action = [this, key = history_key(probe_id_, i)] { show_graph(key, Range::DAY); };
    rows.push_back(value);
    if (!can_calibrate(c.quantity)) continue;
    // Smallest useful correction: 0.01 V, 0.1 A or 0.1 degree.
    const double step = c.quantity == Quantity::VOLTAGE ? 0.01 : 0.1;
    rows.push_back({Row::Kind::STEPPER, std::string(c.name) + " correction",
                    number_text(panel_.registry.offset(index, i), decimals_of(c.quantity)) + " " + unit_of(c.quantity),
                    {}, {},
                    [this, index, i, step](int direction) {
                      panel_.set_offset(probe_id_, i, panel_.registry.offset(index, i) + direction * step);
                    }});
  }
  list_(probe.info().name, rows, [this] { show(Page::PROBES); });
}

// ---------------------------------------------------------- power and features ---

void Ui::build_power_() {
  // "Custom" cannot be chosen: it lights up when the values match no preset.
  Row presets{Row::Kind::CHOICES, {}, {}, {}, {},
              [this](int choice) { panel_.apply_preset(static_cast<Preset>(choice)); },
              false, {"Normal", "Saver", "Custom"}, static_cast<int>(panel_.settings.preset())};
  std::vector<Row> rows{presets};
  for (size_t i = 0; i < SETTING_COUNT; i++) {
    const auto id = static_cast<SettingId>(i);
    if (setting_info(id).page != SettingPage::POWER) continue;
    if (id == SettingId::GAS_INTERVAL_MIN || id == SettingId::WIRED_INTERVAL_S) continue;  // see below
    rows.push_back(setting_row_(id));
    if (id == SettingId::TANK_INTERVAL_MIN) {  // keep the intervals together
      rows.push_back(setting_row_(SettingId::GAS_INTERVAL_MIN));
      rows.push_back({Row::Kind::NOTE, "Every Bluetooth scan also updates the gas level.", {}, {}, {}, {}});
      rows.push_back(setting_row_(SettingId::WIRED_INTERVAL_S));
    }
    if (id == SettingId::BLE_INTERVAL_MIN)
      rows.push_back({Row::Kind::NOTE, "Above 1 min, the last-hour graph has fewer points.", {}, {}, {}, {}});
  }
  rows.push_back({Row::Kind::BUTTON, "Restore defaults", {}, {},
                  [this] {
                    confirm_("Put all power settings back to their defaults?", "Restore",
                             [this] { panel_.restore_defaults(SettingPage::POWER); });
                  },
                  {}});
  list_("Power", rows, [this] { show(Page::SETTINGS); });
}

void Ui::build_features_() {
  list_("Features", setting_rows_(SettingPage::FEATURES), [this] { show(Page::SETTINGS); });
}

// ------------------------------------------------------------- date and time ---

void Ui::build_clock_() {
  std::vector<Row> rows{setting_row_(SettingId::TIME_ZONE)};
  rows.push_back({Row::Kind::NOTE,
                  "The clock sets itself with internet or GPS. Only set it here if there is neither.", {}, {}, {}, {}});
  struct Part {
    const char *name;
    int DateTime::*field;
    int min, max;
  };
  static constexpr Part PARTS[] = {{"Hour", &DateTime::hour, 0, 23},
                                   {"Minute", &DateTime::minute, 0, 59},
                                   {"Day", &DateTime::day, 1, 31},
                                   {"Month", &DateTime::month, 1, 12},
                                   {"Year", &DateTime::year, 2026, 2099}};
  for (const Part &part : PARTS) {
    rows.push_back({Row::Kind::STEPPER, part.name, std::to_string(edit_time_.*part.field), {}, {},
                    [this, &part](int direction) {
                      int &value = edit_time_.*part.field;
                      value += direction;
                      if (value > part.max) value = part.min;
                      if (value < part.min) value = part.max;
                    }});
  }
  rows.push_back({Row::Kind::BUTTON, "Set the clock", {}, {},
                  [this] {
                    edit_time_.second = 0;
                    const int64_t epoch = epoch_from_local(edit_time_, zone_());
                    if (local_time(epoch, zone_()).day != edit_time_.day) {
                      toast_("This date does not exist");  // such as 31 April
                    } else {
                      toast_(panel_.set_time(epoch) ? "Clock set" : "Not possible right now");
                    }
                  },
                  {}, true});
  list_("Date and time", rows, [this] { show(Page::SETTINGS); });
}

// ------------------------------------------------------------------- updates ---

void Ui::build_updates_() {
  const SystemState &state = panel_.state;
  std::string status;
  switch (state.update) {
    case UpdateState::AVAILABLE: status = "Version " + state.new_firmware + " can be installed"; break;
    case UpdateState::INSTALLING: status = "Installing, please wait"; break;
    case UpdateState::FAILED: status = "Last check or update failed"; break;
    case UpdateState::REFUSED: status = "Refused: battery low or pump on"; break;
    default: status = "No update found"; break;
  }
  auto run = [](const std::function<void()> &f) {
    if (f) f();
  };
  std::vector<Row> rows;
  rows.push_back({Row::Kind::INFO, "Version " + state.firmware, {}, status, {}, {}});
  rows.push_back(setting_row_(SettingId::AUTO_UPDATE));
  rows.push_back({Row::Kind::BUTTON, "Look for updates", {}, {},
                  [this, run] {
                    run(panel_.on_check_update);
                    toast_("Looking for updates");
                  },
                  {}});
  const bool found = state.update == UpdateState::AVAILABLE || state.update == UpdateState::REFUSED;
  rows.push_back({Row::Kind::BUTTON, "Install the update", {}, {},
                  [this, run, found] {
                    if (!found) return toast_("No update found");
                    confirm_("Install the new version?\n\nThe panel restarts afterwards. This takes a few minutes.",
                             "Install", [this, run] { run(panel_.on_install_update); });
                  },
                  {}, found});
  if (state.dev_upload) {
    rows.push_back({Row::Kind::BUTTON, "Close the development upload", {}, {}, [this, run] { run(panel_.on_dev_upload); }, {}});
  } else {
    // For the developer: opens a port on the camper's Wi-Fi, so it is asked twice.
    rows.push_back({Row::Kind::BUTTON, "Development upload", {}, {},
                    [this, run] {
                      confirm_("Restart the panel and accept uploads from the camper's Wi-Fi for 10 minutes?", "Restart",
                               [this, run] { run(panel_.on_dev_upload); });
                    },
                    {}});
  }
  list_("Updates", rows, [this] { show(Page::SETTINGS); });
}

}  // namespace camper
