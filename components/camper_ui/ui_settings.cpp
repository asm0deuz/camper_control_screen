// ui_settings.cpp - the settings pages. See ui.h.
//
// The rows come from the settings table in camper_core and from the list of probes,
// so a new setting or probe appears here without changes.
#include "ui.h"

namespace camper {

using protocol::Command;

// The I/O node needs a moment to confirm a change. Until then show what was chosen,
// or a quick second press on + would start from the old value.
int32_t Ui::shown_setting_(SettingId id) const {
  const auto it = pending_.find(id);
  if (it != pending_.end() && now_ms_ - it->second.at_ms < 2000) return it->second.value;
  return model_.settings().get(id);
}

void Ui::change_setting_(SettingId id, int32_t value) {
  if (value == shown_setting_(id)) return;
  pending_[id] = {value, now_ms_};
  model_.send(Command::SET_SETTING, static_cast<uint16_t>(id), value);
}

void Ui::setting_row_(SettingId id) {
  const SettingInfo &info = setting_info(id);
  if (info.format == SettingFormat::ON_OFF) {
    switch_row_(
        info.label, [this, id] { return shown_setting_(id) != 0; },
        [this, id](bool on) {
          auto apply = [this, id, on] { change_setting_(id, on); };
          if (on && id == SettingId::PUMP_FEATURE) {
            confirm_("Is a water pump with its switch module really fitted?", "Yes, fitted", apply);
          } else if (on && id == SettingId::SEND_LOCATION) {
            confirm_("Send the position of the camper to your phone?\n\nThe company that runs the message server can see it.",
                     "Send", apply);
          } else {
            apply();
          }
        });
    return;
  }
  stepper_row_(
      info.label, [this, id] { return setting_text(id, shown_setting_(id)); },
      [this, id](int direction) { change_setting_(id, setting_step(id, shown_setting_(id), direction)); });
}

void Ui::build_settings_() {
  struct Item {
    const char *text;
    Page page;
  };
  static constexpr Item ITEMS[] = {{LV_SYMBOL_LIST "   Probes", Page::PROBES},
                                   {LV_SYMBOL_BATTERY_3 "   Power", Page::POWER},
                                   {LV_SYMBOL_TINT "   Features and warnings", Page::FEATURES},
                                   {LV_SYMBOL_EDIT "   Date and time", Page::CLOCK},
                                   {LV_SYMBOL_DOWNLOAD "   Updates", Page::UPDATES}};
  for (const Item &item : ITEMS) {
    lv_obj_t *row = row_(content_);
    lv_obj_set_flex_grow(label_(row, item.text, &lv_font_montserrat_20, theme::text()), 1);
    label_(row, LV_SYMBOL_RIGHT, &lv_font_montserrat_20, theme::dim());
    on_click_(row, [this, page = item.page] { show(page); });
  }
}

// -------------------------------------------------------------------- probes ---

void Ui::build_probes_() {
  title_("Probes", Page::SETTINGS);
  uint8_t previous = 0;
  for (const auto &c : model_.channels()) {
    if (c.probe_id() == previous) continue;  // one row per probe, showing its first channel
    previous = c.probe_id();
    lv_obj_t *row = row_(content_);
    lv_obj_t *texts = box_(row, theme::card(), 0);
    lv_obj_set_height(texts, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(texts, 1);
    lv_obj_set_flex_flow(texts, LV_FLEX_FLOW_COLUMN);
    label_(texts, c.probe_name, &lv_font_montserrat_20, theme::text());
    bind_text_(label_(texts, "", &lv_font_montserrat_16, theme::dim()), [this, key = c.key, q = c.quantity] {
      const Reading r = reading_(key);
      return r.status == Status::OK ? value_text(r, q) + ", " + status_text(r) : status_text(r);
    });
    label_(row, c.enabled ? "On" : "Off", &lv_font_montserrat_20, c.enabled ? theme::text() : theme::dim());
    label_(row, LV_SYMBOL_RIGHT, &lv_font_montserrat_20, theme::dim());
    on_click_(row, [this, id = previous] { show_probe(id); });
  }
}

void Ui::build_probe_() {
  const ChannelView *first = nullptr;
  bool leisure = false;
  for (const auto &c : model_.channels()) {
    if (c.probe_id() != probe_id_) continue;
    if (first == nullptr) first = &c;
    leisure |= c.role == Role::LEISURE_VOLTAGE;
  }
  if (first == nullptr) return show(Page::PROBES);
  title_(first->probe_name, Page::PROBES);
  switch_row_(
      "In use", [this, key = first->key] { return channel_(key) != nullptr && channel_(key)->enabled; },
      [this, leisure](bool on) {
        auto apply = [this, on] { model_.send(Command::SET_PROBE_ENABLED, probe_id_, on); };
        if (!on && leisure) {
          confirm_("Without this probe there is no warning for a low battery.", "Switch off", apply);
        } else {
          apply();
        }
      });
  if (!first->enabled) return;
  for (const auto &c : model_.channels()) {
    if (c.probe_id() != probe_id_) continue;
    lv_obj_t *row = info_row_(content_, c.name, [this, key = c.key, q = c.quantity] {
      const Reading r = reading_(key);
      return r.status == Status::OK ? value_text(r, q) : status_text(r);
    });
    if (c.history) on_click_(row, [this, key = c.key] { show_graph(key, Range::DAY); });
    if (!can_calibrate(c.quantity)) continue;
    // Smallest useful correction: 0.01 V, 0.1 A or 0.1 degree, in units of 0.001.
    const int step = c.quantity == Quantity::VOLTAGE ? 10 : 100;
    stepper_row_(
        "    Correction",
        [this, key = c.key, q = c.quantity] {
          const ChannelView *view = channel_(key);
          return number_text(view ? view->offset : 0, decimals_of(q)) + " " + unit_of(q);
        },
        [this, key = c.key, step](int direction) {
          const ChannelView *view = channel_(key);
          if (view == nullptr) return;
          model_.send(Command::SET_OFFSET, key, static_cast<int32_t>(std::lround(view->offset * 1000)) + direction * step);
        });
  }
}

// ---------------------------------------------------------- power and features ---

void Ui::build_power_() {
  title_("Power", Page::SETTINGS);
  lv_obj_t *presets = box_(content_, theme::page(), 0);
  lv_obj_set_size(presets, LV_PCT(100), 48);
  lv_obj_set_flex_flow(presets, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(presets, 8, 0);
  struct Choice {
    const char *name;
    Preset preset;
  };
  for (const Choice choice : {Choice{"Normal", Preset::NORMAL}, {"Saver", Preset::SAVER}, {"Custom", Preset::CUSTOM}}) {
    // "Custom" cannot be chosen: it lights up when the values match no preset.
    lv_obj_t *button = button_(presets, choice.name, [this, choice] {
      if (choice.preset != Preset::CUSTOM) model_.send(Command::APPLY_PRESET, 0, static_cast<int32_t>(choice.preset));
    });
    lv_obj_set_flex_grow(button, 1);
    refresh_([this, button, choice] {
      const bool active = model_.settings().preset() == choice.preset;
      lv_obj_set_style_bg_color(button, active ? theme::accent() : theme::control(), 0);
    });
  }
  for (size_t i = 0; i < SETTING_COUNT; i++) {
    const auto id = static_cast<SettingId>(i);
    if (setting_info(id).page != SettingPage::POWER) continue;
    if (!hooks_.can_deep_sleep && (id == SettingId::DEEP_SLEEP_MIN || id == SettingId::SLEEP_ON_MAIN_OFF)) continue;
    setting_row_(id);
    if (id == SettingId::BLE_INTERVAL_MIN) {
      label_(content_, "Above 1 min, the last-hour graph has fewer points.", &lv_font_montserrat_16, theme::dim());
    }
  }
  button_(content_, "Restore defaults", [this] {
    confirm_("Put all power settings back to their defaults?", "Restore", [this] {
      model_.send(Command::RESTORE_DEFAULTS, 0, static_cast<int32_t>(SettingPage::POWER));
    });
  });
}

void Ui::build_features_() {
  title_("Features and warnings", Page::SETTINGS);
  for (size_t i = 0; i < SETTING_COUNT; i++) {
    const auto id = static_cast<SettingId>(i);
    if (setting_info(id).page == SettingPage::FEATURES) setting_row_(id);
  }
}

// ------------------------------------------------------------- date and time ---

void Ui::build_clock_() {
  title_("Date and time", Page::SETTINGS);
  setting_row_(SettingId::TIME_ZONE);
  lv_obj_t *note = label_(content_, "The clock sets itself with internet or GPS. Only set it here if there is neither.",
                          &lv_font_montserrat_16, theme::dim());
  lv_obj_set_width(note, LV_PCT(95));

  const int zone = model_.settings().get(SettingId::TIME_ZONE);
  edit_time_ = local_time(time_valid(model_.epoch()) ? model_.epoch() : EARLIEST_VALID_TIME, zone);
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
    stepper_row_(
        part.name, [this, &part] { return std::to_string(edit_time_.*part.field); },
        [this, &part](int direction) {
          int &value = edit_time_.*part.field;
          value += direction;
          if (value > part.max) value = part.min;
          if (value < part.min) value = part.max;
        });
  }
  button_(
      content_, "Set the clock",
      [this, zone] {
        edit_time_.second = 0;
        const int64_t epoch = epoch_from_local(edit_time_, zone);
        const DateTime check = local_time(epoch, zone);
        if (check.day != edit_time_.day) return toast_("This date does not exist");  // such as 31 April
        model_.send(Command::SET_TIME, 0, static_cast<int32_t>(static_cast<uint32_t>(epoch)));
        toast_("Clock set");
      },
      true);
}

// ------------------------------------------------------------------- updates ---

void Ui::build_updates_() {
  title_("Updates", Page::SETTINGS);
  info_row_(content_, "I/O board", [this] {
    using protocol::UpdateState;
    switch (model_.update_state()) {
      case UpdateState::AVAILABLE: return model_.firmware() + ", new: " + model_.new_firmware();
      case UpdateState::INSTALLING: return std::string("Installing...");
      case UpdateState::FAILED: return model_.firmware() + ", check failed";
      case UpdateState::REFUSED: return std::string("Refused: battery low or pump on");
      default: return model_.firmware();
    }
  });
  info_row_(content_, "Screen", [this] {
    const std::string status = hooks_.update_status ? hooks_.update_status() : "";
    return hooks_.version + (status.empty() ? "" : ", " + status);
  });
  setting_row_(SettingId::AUTO_UPDATE);
  button_(content_, LV_SYMBOL_REFRESH "  Look for updates", [this] {
    model_.send(Command::CHECK_UPDATE);
    toast_("Looking for updates");
  });
  // Listed first on purpose: if the versions no longer match, the screen can still
  // update itself, but it can no longer give commands to the I/O board.
  button_(content_, "Install on the I/O board", [this] {
    if (model_.update_state() != protocol::UpdateState::AVAILABLE) return toast_("No update found");
    confirm_("Install the new version on the I/O board?\n\nIt restarts afterwards.", "Install",
             [this] { model_.send(Command::INSTALL_UPDATE); });
  });
  if (hooks_.update_screen) {
    button_(content_, "Update the screen", [this] {
      confirm_("Look for a new version for the screen and install it?", "Update", hooks_.update_screen);
    });
  }
  // For the developer: opens a port on the camper's Wi-Fi, so it is asked twice.
  button_(content_, "Development upload", [this] {
    confirm_("Restart both boards and accept uploads from the camper's Wi-Fi for 10 minutes?", "Restart", [this] {
      model_.send(Command::DEV_UPLOAD, 0, 1);
      if (hooks_.open_upload) hooks_.open_upload();
    });
  });
}

}  // namespace camper
